#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <fcntl.h>
#include <string.h>
#ifdef __linux__
#include <ctype.h>
#include <linux/input.h>
#else
#include <linux/ctype.h>
#include <hcuapi/input.h>
#include <kernel/lib/fdt_api.h>
#endif

#include <hcuapi/avsync.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <inttypes.h>
#include <time.h>
#include <log_inner.h>
#include <hsvc_bt.h>
#include <hudi/hudi_bluetooth.h>
#include <hudi/hudi_gpio.h>
#include <hsvc_property.h>
#include <hsvc_cast_hid.h>
#include <hidalgo/hccast_hid.h>
#if defined(CONFIG_HSVC_BT_HBT_USB)
#include <hudi/hudi_sysnotify.h>
#include <hcuapi/sys-blocking-notify.h>
#include <hsvc_net_mgr.h>
#include <unistd.h>
#include <time.h>
#endif
// 让部分警告提升为报错
#pragma GCC diagnostic error "-Wreturn-type"
#pragma GCC diagnostic error "-Wincompatible-pointer-types"
#pragma GCC diagnostic error "-Wformat"

#define TODO() fprintf(stderr, "[WARNING] (%s: %d) %s is incomplete!\n", __FILE__, __LINE__, __func__)
#define UNTESTED() fprintf(stderr, "[WARNING] (%s: %d) %s is untested!\n", __FILE__, __LINE__, __func__)
#define HSVC_BT_MSG_INTERNAL_SAVE_SOC_TIME_AND_ACK ((uint16_t)0xFF04)

#if defined(CONFIG_HSVC_BT_HBT_USB)
/* Debug switch:
 * 1: force HID descriptor to mouse-only for quick BLE HID verification.
 * 0: keep normal descriptor selection by property.
 */
#ifndef HSVC_BT_HID_FORCE_MOUSE_DISC
#define HSVC_BT_HID_FORCE_MOUSE_DISC 0
#endif

#ifndef HSVC_BT_HID_TRACE_ENABLE
#define HSVC_BT_HID_TRACE_ENABLE 0
#endif

#ifndef HSVC_BT_HID_TP_TRACE_ENABLE
#define HSVC_BT_HID_TP_TRACE_ENABLE 0
#endif

#if HSVC_BT_HID_TRACE_ENABLE
#define BT_HID_TRACE_LOG(level, ...) hsvc_log((level), __VA_ARGS__)
#else
#define BT_HID_TRACE_LOG(level, ...) ((void)0)
#endif

#if HSVC_BT_HID_TP_TRACE_ENABLE
#define BT_HID_TP_TRACE_LOG(...) hsvc_log(HSVC_LL_NOTICE, __VA_ARGS__)
#else
#define BT_HID_TP_TRACE_LOG(...) ((void)0)
#endif

static bool BTHbtUsbIsClassicOnlyMode(void)
{
	hudi_bluetooth_hbt_usb_transport_mode_e mode;

	if (hudi_bluetooth_hbt_usb_transport_mode_get(&mode) != 0)
		return false;

	return mode == HUDI_BLUETOOTH_HBT_USB_TRANSPORT_CLASSIC_ONLY;
}
#endif

typedef struct {
	struct hlist_head list;
	char mac[6];
	char name[128];
	HsvcBtDeviceStatus status;
} BtDeviceListItem;

typedef struct {
	char hidName[32];
	HsvcPropertyCastHidCtrlDevice dev;
	HsvcPropertyCastHidCtrlChannel channel;
} BtHidProperty;

typedef struct {
	bool isReady;
	bool hidSvcInit;
	bool sppConnected;
	int numInqDevice;
	int numSaveDevice;
	unsigned char mac[6];
	unsigned char version[32];
	pthread_mutex_t mutex;
	hudi_handle handle;
	Identity propertyId;
	Identity castHidId;
	BtHidProperty hidProp;
	struct hlist_head inqListHead;
	struct hlist_head saveListHead;
	HsvcBtSppUuid sppUuid;
	HsvcBtConfigReq config;
	int (*sppRxPacket)(unsigned char *data, unsigned int len);
	bool ebikeMeterStatusValid;
	bool ebikeLedStatusValid;
	HsvcBtEbikeMeterStatus ebikeMeterStatus;
	HsvcBtEbikeLedStatus ebikeLedStatus;
} BtMgr;

static BtMgr g_btMgr = {0};
static int g_btBacklightPinnum = -1;
static uint8_t g_btDefSignalCh[10] = {0};

static void BTPostAsyncSaveSocTimeAndAck(void)
{
	Identity id = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	Request request = { 0 };
	if (id.serviceId == INVALID_INDEX) {
		hsvc_log(HSVC_LL_WARNING, "SOC time: get BT service identity failed\n");
		return;
	}
	request.msgId = HSVC_BT_MSG_INTERNAL_SAVE_SOC_TIME_AND_ACK;
	if (SAMGR_SendRequest((const Identity *)&id, &request, NULL) != 0)
		hsvc_log(HSVC_LL_WARNING, "SOC time: post save-and-ack message failed\n");
}
static int BTSaveSystemTimeToBluetooth(void)
{
	time_t now = time(NULL);
	struct tm local_time;
	hudi_bluetooth_date_time_t date_time = { 0 };
	if (now == (time_t)-1 || localtime_r(&now, &local_time) == NULL)
		return -1;
	date_time.year = (uint16_t)(local_time.tm_year + 1900);
	date_time.month = (uint8_t)(local_time.tm_mon + 1);
	date_time.day = (uint8_t)local_time.tm_mday;
	date_time.hour = (uint8_t)local_time.tm_hour;
	date_time.minute = (uint8_t)local_time.tm_min;
	date_time.second = (uint8_t)local_time.tm_sec;
	hsvc_log(HSVC_LL_NOTICE,
		"SOC time: save %04u-%02u-%02u %02u:%02u:%02u before shutdown\n",
		(unsigned)date_time.year, (unsigned)date_time.month, (unsigned)date_time.day,
		(unsigned)date_time.hour, (unsigned)date_time.minute, (unsigned)date_time.second);
	return hudi_bluetooth_soc_date_time_set(g_btMgr.handle, &date_time);
}
static void BtPublishOnStatUpdate(unsigned int status)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = { 0 };

	if (status == (unsigned int)HUDI_BLUETOOTH_ON_STAT_ACC)
		notify.notifyType = HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_ACC_BOOT;
	else if (status == (unsigned int)HUDI_BLUETOOTH_ON_STAT_COLD)
		notify.notifyType = HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_COLD_BOOT;
	else
		return;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static void BtPublishConnectStatusUpdate(unsigned int status)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = { 0 };

	if (status == (unsigned int)HUDI_BLUETOOTH_CONNECT_REPORT_DISCONNECTED)
		notify.notifyType = HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_DISCONNECTED;
	else if (status == (unsigned int)HUDI_BLUETOOTH_CONNECT_REPORT_CONNECTED)
		notify.notifyType = HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_CONNECTED;
	else if (status == (unsigned int)HUDI_BLUETOOTH_CONNECT_REPORT_SHUTDOWN_REQUEST)
		notify.notifyType = HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_SHUTDOWN_REQUEST;
	else
		return;

	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	if (status == (unsigned int)HUDI_BLUETOOTH_CONNECT_REPORT_SHUTDOWN_REQUEST) {
		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		SAMGR_SendRequest((const Identity *)&g_btMgr.propertyId, &request, NULL);
		BTPostAsyncSaveSocTimeAndAck();
	}
}

#if defined(CONFIG_HSVC_BT_HBT_USB)
static pthread_mutex_t g_btInitLock = PTHREAD_MUTEX_INITIALIZER;
static bool g_btInitStarted = false;
static bool g_btNetMgrHostapReady = false;
static Consumer g_btNetMgrConsumer = { .identity = INVALID_IDENTITY, .Notify = NULL };
/* Internal async message posted to BT service task. */
#define HSVC_BT_MSG_INTERNAL_TRY_INIT_ASYNC ((uint16_t)0xFF01)
#define HSVC_BT_MSG_INTERNAL_USB_BT_DISCONNECT_DETACH ((uint16_t)0xFF02)
#define HSVC_BT_MSG_INTERNAL_USB_BT_CONNECT_ATTACH ((uint16_t)0xFF03)
/* True after successful hudi_bluetooth_hbt_usb_attach; cleared after USB-notify-driven power_off. */
static bool g_btHbtUsbHalReady = false;
/* USB physical presence and queued detach state, used to survive host/device role switches. */
static bool g_btUsbHbtPresent = false;
static bool g_btUsbHbtDetachPending = false;
/* A fresh CONNECT arrived while old DISCONNECT detach was still running.
 * This must survive any later stale disconnect notifications from the old role/device. */
static bool g_btUsbHbtReconnectAfterDetach = false;
/* Registered once from Initialize() so CONNECT is not missed before stack exists. */
static bool g_btUsbHotplugRegistered = false;
static bool g_btUsbHotplugRegDisconnectOk = false;
static bool g_btUsbHotplugRegConnectOk = false;
/* USB enumerated before hostapd/wifi reported ready; flush init when netmgr notifies. */
static bool g_btUsbHbtInitPendingAfterHostap = false;
/* Delay before flushing pending USB-BT attach after network/AirP2P ready (ms). */
#ifndef HSVC_BT_HBT_USB_DEFERRED_ATTACH_DELAY_MS
#define HSVC_BT_HBT_USB_DEFERRED_ATTACH_DELAY_MS 500
#endif
static uint32_t g_btUsbHbtDeferredAttachGen = 0;
#ifndef HSVC_BT_HBT_USB_RECONNECT_ATTACH_DELAY_MS
#define HSVC_BT_HBT_USB_RECONNECT_ATTACH_DELAY_MS 1500
#endif
static bool g_btUsbHbtReconnectAttachDelayPending = false;
/* USB_BT_NOTIFY_CONNECT: require netmgr hostapd-ready before starting HBT stack (Carplay).
 * Set to 0 in CFLAGS (e.g. -DHSVC_BT_HBT_USB_REQUIRE_HOSTAP_READY=0) for USB-only bring-up. */
#ifndef HSVC_BT_HBT_USB_REQUIRE_HOSTAP_READY
#define HSVC_BT_HBT_USB_REQUIRE_HOSTAP_READY 1
#endif
#endif

#if defined(CONFIG_HSVC_BT_HBT_USB)
static int BTRfOffWithTrace(const char *reason, uint16_t msgId)
{
	int ret;
	hsvc_log(HSVC_LL_NOTICE, "[BT_SHUTDOWN_TRACE] rf_off trigger: reason=%s msgId=%u handle=%p",
		reason ? reason : "unknown", (unsigned int)msgId, g_btMgr.handle);
	ret = hudi_bluetooth_rf_off(g_btMgr.handle);
	hsvc_log(HSVC_LL_NOTICE, "[BT_SHUTDOWN_TRACE] rf_off done: reason=%s msgId=%u ret=%d",
		reason ? reason : "unknown", (unsigned int)msgId, ret);
	return ret;
}


#endif

static void BTSppConnectedSet(bool connected)
{
	pthread_mutex_lock(&g_btMgr.mutex);
	g_btMgr.sppConnected = connected;
	if (!connected)
		memset(&g_btMgr.sppUuid, 0, sizeof(g_btMgr.sppUuid));
	pthread_mutex_unlock(&g_btMgr.mutex);
}

static void BTSppUuidSet(HsvcBtSppUuid uuid)
{
	pthread_mutex_lock(&g_btMgr.mutex);
	if (uuid.length > 0) {
		g_btMgr.sppUuid = uuid;
		g_btMgr.sppConnected = true;
	} else {
		memset(&g_btMgr.sppUuid, 0, sizeof(g_btMgr.sppUuid));
		g_btMgr.sppConnected = false;
	}
	pthread_mutex_unlock(&g_btMgr.mutex);
}

static HsvcBtSppUuid BTSppUuidGet(void)
{
	HsvcBtSppUuid uuid = {0};

	pthread_mutex_lock(&g_btMgr.mutex);
	if (g_btMgr.sppConnected)
		uuid = g_btMgr.sppUuid;
	pthread_mutex_unlock(&g_btMgr.mutex);
	return uuid;
}

static void BTEbikeMeterStatusSet(const HsvcBtEbikeMeterStatus *status)
{
	pthread_mutex_lock(&g_btMgr.mutex);
	g_btMgr.ebikeMeterStatus = *status;
	g_btMgr.ebikeMeterStatusValid = true;
	pthread_mutex_unlock(&g_btMgr.mutex);
}

static bool BTEbikeMeterStatusGet(HsvcBtEbikeMeterStatus *status)
{
	bool valid;

	pthread_mutex_lock(&g_btMgr.mutex);
	valid = g_btMgr.ebikeMeterStatusValid;
	if (valid)
		*status = g_btMgr.ebikeMeterStatus;
	pthread_mutex_unlock(&g_btMgr.mutex);
	return valid;
}

static void BTEbikeLedStatusSet(const HsvcBtEbikeLedStatus *status)
{
	pthread_mutex_lock(&g_btMgr.mutex);
	g_btMgr.ebikeLedStatus = *status;
	g_btMgr.ebikeLedStatusValid = true;
	pthread_mutex_unlock(&g_btMgr.mutex);
}

static bool BTEbikeLedStatusGet(HsvcBtEbikeLedStatus *status)
{
	bool valid;

	pthread_mutex_lock(&g_btMgr.mutex);
	valid = g_btMgr.ebikeLedStatusValid;
	if (valid)
		*status = g_btMgr.ebikeLedStatus;
	pthread_mutex_unlock(&g_btMgr.mutex);
	return valid;
}

static int GetHlistLen(struct hlist_head *head)
{
	int len = 0;
	BtDeviceListItem *node, *pos;

	hlist_for_each_entry_safe(node, pos, head, list) {
		len++;
	}

	return len;
}

static void * HlistAt(struct hlist_head *head, int n)
{
	BtDeviceListItem *node, *pos;
	int i = 0;

	hlist_for_each_entry_safe(node, pos, head, list) {
		if (i == n) {
			return node;
		}
		i++;
	}

	return NULL;
}

static bool DeviceListItemContain(struct hlist_head *head, hudi_bluetooth_device_t * res)
{
	/* res is contain in savedevicelist */
	if (GetHlistLen(head)) {
		BtDeviceListItem *pos, *n ;
		hlist_for_each_entry_safe(pos, n, head, list) {
			if (memcmp(pos->mac, res->mac, sizeof(res->mac)) == 0) {
				hsvc_log(HSVC_LL_NOTICE, "device contain in bt list\n");
				return true;
			}
		}
	}

	return false;
}

static bool StrIsSpace(char *str)
{
	for (int i = 0; str[i] != '\0'; i++) {
		if (!isspace((unsigned char)str[i])
		&& !iscntrl((unsigned char)str[i])) {
			return false;
		}
	}
	return true;
}

static int DeviceListItemAddTail(struct hlist_head *head, hudi_bluetooth_device_t *res, HsvcBtDeviceStatus status)
{
	BtDeviceListItem *newDevice = NULL;

	if (head == NULL  || res == NULL)
		return -1;

	newDevice = (BtDeviceListItem *)malloc(sizeof(BtDeviceListItem));
	if (newDevice == NULL)
		return -1;

	memcpy(newDevice->mac, res->mac, sizeof(res->mac));
	memcpy(newDevice->name, res->name, sizeof(res->name));
	newDevice->status = status;
	hlist_add_tail(&newDevice->list, head);

	return 0;

}

static int DeviceListItemAdd(struct hlist_head *head, hudi_bluetooth_device_t *res, HsvcBtDeviceStatus status)
{
	BtDeviceListItem *newDevice = NULL;

	if (head == NULL  || res == NULL)
		return -1;

	newDevice = (BtDeviceListItem *)malloc(sizeof(BtDeviceListItem));
	if (newDevice == NULL)
		return -1;

	memcpy(newDevice->mac, res->mac, sizeof(res->mac));
	memcpy(newDevice->name, res->name, sizeof(res->name));
	newDevice->status = status;
	hlist_add(&newDevice->list, head);

	return 0;

}

static int DeviceListItemRemove(struct hlist_head *head, hudi_bluetooth_device_t *res)
{
	BtDeviceListItem *pos, *n;

	if (head == NULL  || res == NULL)
		return -1;
	hlist_for_each_entry_safe(pos, n, head, list) {
		if (memcmp(pos->mac, res->mac, sizeof(res->mac)) == 0) {
			hlist_del(&pos->list);
			free(pos);
		}
	}
	return 0;

}

static int BTInquiryDeviceListItemAddTail(hudi_bluetooth_device_t *res)
{
	int ret = -1;
	pthread_mutex_lock(&g_btMgr.mutex);
	if (DeviceListItemContain(&g_btMgr.saveListHead, res)) {
		pthread_mutex_unlock(&g_btMgr.mutex);
		return ret;
	}
#ifdef CONFIG_HSVC_BT_AC6966B
	if (DeviceListItemContain(&g_btMgr.inqListHead, res)) {
		pthread_mutex_unlock(&g_btMgr.mutex);
		return ret;
	}
#endif
	ret = DeviceListItemAddTail(&g_btMgr.inqListHead, res, HSVC_BT_DEVICE_STATUS_DISCONNECTED);
	if (ret) {
		pthread_mutex_unlock(&g_btMgr.mutex);
		return ret;
	}
	g_btMgr.numInqDevice++;

	pthread_mutex_unlock(&g_btMgr.mutex);
	return ret;
}

static int BTInquiryDeviceListItemRemove(hudi_bluetooth_device_t *res)
{
	pthread_mutex_lock(&g_btMgr.mutex);
	DeviceListItemRemove(&g_btMgr.inqListHead, res);
	g_btMgr.numInqDevice--;
	pthread_mutex_unlock(&g_btMgr.mutex);
	return 0;
}

static int BTInquiryDeviceListReset(void)
{
	pthread_mutex_lock(&g_btMgr.mutex);
	g_btMgr.numInqDevice = 0;
	BtDeviceListItem *pos, *n;
	hlist_for_each_entry_safe(pos, n, &g_btMgr.inqListHead, list) {
		if (pos) {
			hlist_del(&pos->list);
			free(pos);
		}
	}
	pthread_mutex_unlock(&g_btMgr.mutex);
	return 0 ;
}

static int BTSaveDeviceListItemAdd(hudi_bluetooth_device_t *res)
{
	int ret = -1;
	pthread_mutex_lock(&g_btMgr.mutex);
	/* add it into savelist , if it in save list change its status */
	if (DeviceListItemContain(&g_btMgr.saveListHead, res)) {
		BtDeviceListItem *pos, *n;
		hlist_for_each_entry_safe(pos, n, &g_btMgr.saveListHead, list) {
			if (memcmp(pos->mac, res->mac, sizeof(res->mac)) == 0) {
				pos->status = HSVC_BT_DEVICE_STATUS_CONNECTED;
				/* connect device is in savedevicelist, change its status */
			}
		}

	} else {
		/* BTProperty SaveDeviceList get, same item do not add  */
		ret = DeviceListItemAdd(&g_btMgr.saveListHead, res, HSVC_BT_DEVICE_STATUS_CONNECTED);

		if (ret) {
			pthread_mutex_unlock(&g_btMgr.mutex);
			return ret;
		}
		g_btMgr.numSaveDevice++;

		if (GetHlistLen(&g_btMgr.saveListHead) > CONFIG_HSVC_BT_MAX_SAVED_DEVICE) {
			BtDeviceListItem *lastItem = hlist_last_entry(&g_btMgr.saveListHead, BtDeviceListItem, list);
			hlist_del(&lastItem->list);
			free(lastItem);
			g_btMgr.numSaveDevice--;
		}

		HsvcPropertyBtParam *req = malloc(sizeof(*req));
		if(!req) {
			pthread_mutex_unlock(&g_btMgr.mutex);
			return -1;
		}

		memset(req, 0, sizeof(HsvcPropertyBtParam));
		BtDeviceListItem *pos,*n ;
		int i = 0;
		hlist_for_each_entry_safe(pos, n, &g_btMgr.saveListHead, list) {
			memcpy(req->info[i].mac, pos->mac, sizeof(pos->mac));
			memcpy(req->info[i].name, pos->name, sizeof(pos->name));
			req->num++;
			i++;
		}

#if 0
		for (int i = 0; i < req->num; i++) {
			hsvc_log(HSVC_LL_NOTICE, "%s req->info.name: %s", __func__, req->info[i].name);
		}
#endif

		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_SET_BT_PARAM;
		request.data = req;
		request.len = sizeof(*req);
		SAMGR_SendRequest((const Identity *)&g_btMgr.propertyId, &request, NULL);

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_btMgr.propertyId, &request, NULL);

	}
	pthread_mutex_unlock(&g_btMgr.mutex);
	return ret;
}

static void BTPropertyOnOffSaveRequest(int onoff)
{
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_SET_BT_ONOFF;
	request.data = (void *)onoff;
	request.len = 0;
	SAMGR_SendRequest((const Identity*)&g_btMgr.propertyId, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = NULL;
	request.len = 0;
	SAMGR_SendRequest((const Identity *)&g_btMgr.propertyId, &request, NULL);
}

static void* BTSaveDeviceListGetDisconnItem(void)
{
	BtDeviceListItem *pos, *n;
	BtDeviceListItem *item = NULL;
	pthread_mutex_lock(&g_btMgr.mutex);
	if (g_btMgr.numSaveDevice == 0) {
		pthread_mutex_unlock(&g_btMgr.mutex);
		return NULL;
	}

	hlist_for_each_entry_safe(pos, n, &g_btMgr.saveListHead, list) {
		if (pos && pos->status == HSVC_BT_DEVICE_STATUS_CONNECTED)
			item = pos;
	}
	pthread_mutex_unlock(&g_btMgr.mutex);
	return item;
}

static int BTSaveDeviceListGetDisconnItemIndex(void)
{
	int i = -1;
	pthread_mutex_lock(&g_btMgr.mutex);
	BtDeviceListItem *pos, *n;
	hlist_for_each_entry_safe(pos, n, &g_btMgr.saveListHead, list) {
		if (pos->status == HSVC_BT_DEVICE_STATUS_CONNECTED) {
			pthread_mutex_unlock(&g_btMgr.mutex);
			return i;
		}
		i++;
	}
	pthread_mutex_unlock(&g_btMgr.mutex);
	return -1;
}

static int BTSaveDeviceListItemRemove(hudi_bluetooth_device_t *res)
{
	/* remove its node and send req to save in property */
	int ret = -1;
	pthread_mutex_lock(&g_btMgr.mutex);
	ret = DeviceListItemRemove(&g_btMgr.saveListHead, res);
	if (ret) {
		pthread_mutex_unlock(&g_btMgr.mutex);
		return ret;
	}
	g_btMgr.numSaveDevice--;

	HsvcPropertyBtParam *req = malloc(sizeof(*req));
	BtDeviceListItem *pos,*n ;
	if (!req) {
		pthread_mutex_unlock(&g_btMgr.mutex);
		return -1;
	}

	memset(req, 0, sizeof(HsvcPropertyBtParam));
	int i = 0;
	hlist_for_each_entry_safe(pos, n, &g_btMgr.saveListHead, list) {
		memcpy(req->info[i].mac, pos->mac, sizeof(pos->mac));
		memcpy(req->info[i].name, pos->name, sizeof(pos->name));
		req->num++;
		i++;
	}

#if 0
	for (int i = 0; i < req->num; i++) {
		hsvc_log(HSVC_LL_NOTICE, "%s req->info.name: %s", __func__, req->info[i].name);
	}
#endif
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_SET_BT_PARAM;
	request.data = req;
	request.len = sizeof(*req);
	SAMGR_SendRequest((const Identity*)&g_btMgr.propertyId, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = NULL;
	request.len = 0;
	SAMGR_SendRequest((const Identity *)&g_btMgr.propertyId, &request, NULL);

	pthread_mutex_unlock(&g_btMgr.mutex);
	return ret;
}

static HsvcBtGetDeviceListResp *BTGetDeviceListinfo(struct hlist_head *head)
{
	pthread_mutex_lock(&g_btMgr.mutex);
	int num = GetHlistLen(head);
	int infoSize = sizeof(HsvcBtGetDeviceListResp)  + num * sizeof(HsvcBtDeviceItem);
	HsvcBtGetDeviceListResp *resp = (HsvcBtGetDeviceListResp *)malloc(infoSize);
	if (!resp) {
		pthread_mutex_unlock(&g_btMgr.mutex);
		return NULL;
	}

	memset(resp, 0, infoSize);
	resp->num = num;
	int i = 0;
	BtDeviceListItem *pos,*n ;
	hlist_for_each_entry_safe(pos, n, head, list) {
		resp->item[i].index = i;
		resp->item[i].status = pos->status;
		memcpy(resp->item[i].mac, pos->mac, sizeof(pos->mac));
		memcpy(resp->item[i].name, pos->name, sizeof(pos->name));
		i++;
	}

	pthread_mutex_unlock(&g_btMgr.mutex);
	return resp;
}

static void BTGetParamPropertyRequestCallback(const Request *request, const Response *response)
{
	/* when reboot , get property save device into g_btMgr.saveListHead
	 * and get property rf onoff param */
	if(!response->data)
		return;

	HsvcPropertyBtParam *btParam = (HsvcPropertyBtParam*)response->data;
	hudi_bluetooth_device_t res;
	for (int i = 0; i < btParam->num; i++) {
		memcpy(res.mac, btParam->info[i].mac, sizeof(res.mac));
		memcpy(res.name, btParam->info[i].name, sizeof(res.name));
		/* if prop->btparam has contain into savelistHead abandon */
		if (!DeviceListItemContain(&g_btMgr.saveListHead, &res)){
			DeviceListItemAddTail(&g_btMgr.saveListHead, &res, HSVC_BT_DEVICE_STATUS_DISCONNECTED);
			g_btMgr.numSaveDevice++;
		}
		hsvc_log(HSVC_LL_NOTICE, "btParam->info.name %s ", btParam->info[i].name);
	}

	return ;
}

static void BTGetOnoffPropertyRequestCallback(const Request *request, const Response *response)
{
	int onoff = (int)response->data;
	if (onoff) {
		hudi_bluetooth_rf_on(g_btMgr.handle);
		hsvc_log(HSVC_LL_NOTICE, "BT First PowerOn,Reconnect BTDevice\n");
	} else {
		hudi_bluetooth_rf_off(g_btMgr.handle);
	}

	return;
}

static void BTSetVideoDelayMs(int value) {
	hudi_bluetooth_status_e sta = 0;
	int fd = open("/dev/avsync0", O_WRONLY);
	if( fd < 0) {
		printf("open /dev/avsync0 failed, ret=%d\n", fd);
    	return;
	}
	hudi_bluetooth_status_get(g_btMgr.handle, &sta);
	if(sta == HUDI_BLUETOOTH_STATUS_CONNECTED) {
		uint32_t delayMs = value < 0 ? 0 : value;
		ioctl(fd, AVSYNC_SET_VIDEO_DELAY_MS, delayMs);
		ioctl(fd, AVSYNC_GET_VIDEO_DELAY_MS, &delayMs);
		printf("video delay: %d ms\n", (int)delayMs);
	}
	close(fd);
}

static void BTVideoDelayMsZero(void) {
	int fd = open("/dev/avsync0", O_WRONLY);
	if( fd < 0) {
		printf("open /dev/avsync0 failed, ret=%d\n", fd);
    	return;
	}
	uint32_t delayMs = 0;
	ioctl(fd, AVSYNC_SET_VIDEO_DELAY_MS, delayMs);
	ioctl(fd, AVSYNC_GET_VIDEO_DELAY_MS, &delayMs);
	printf("video delay set zero: %d ms\n", (int)delayMs);
	close(fd);

}

static void BTSetVideoDelayPropertyCallback(const Request *request, const Response *response)
{
	int delayMs = (int)response->data;
	BTSetVideoDelayMs(delayMs);
}

static void BTSetVideoDelayPropertyRequest(void)
{
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_GET_BT_VIDEO_DELAY;
	request.data = NULL;
	request.len = 0;
	SAMGR_SendRequest((const Identity*)&g_btMgr.propertyId, &request, BTSetVideoDelayPropertyCallback);
}

static void PropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (!g_btMgr.handle)
		return;

	hsvc_log(HSVC_LL_DEBUG, "%s %d \n", __func__, notify->msgType);
	switch (notify->msgType) {
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_VOLUME :
	case HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME : {
		// volume range 0-100 for bluetooth volume
		unsigned int volume = (unsigned int)notify->value;
		#ifndef CONFIG_HSVC_BT_AC6966YY
		hudi_bluetooth_dac_set(g_btMgr.handle,volume);
		#endif
		hudi_bluetooth_volume_set(g_btMgr.handle,volume);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_BT_VIDEO_DELAY : {
		int delayMs = (int)notify->value;
		BTSetVideoDelayMs(delayMs);
		break;
	}
#if defined(CONFIG_HSVC_BT_AC6966YY)
#else
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_MODE : {
		unsigned int eq_mode = (unsigned int)notify->value;
		unsigned int eq_mode_maps[] = {
			0, HUDI_BLUETOOTH_FMRX_DAC_EQ_ROCK, HUDI_BLUETOOTH_FMRX_DAC_EQ_POP, HUDI_BLUETOOTH_FMRX_DAC_EQ_JAZZ, HUDI_BLUETOOTH_FMRX_DAC_EQ_CLASSICAL, 0
		};
		if (eq_mode >= sizeof(eq_mode_maps) / sizeof(eq_mode_maps[0]))
			eq_mode = 0; /* EQ_CUSTOM 等无映射模式按0处理，避免越界 */
		hudi_bluetooth_fmrx_dac_eq_mode_e bt_eq_mode = eq_mode_maps[eq_mode];
		hudi_bluetooth_fmrx_dac_eq_mode_set(g_btMgr.handle, bt_eq_mode);
		break;
	}
#endif
	default :
		break;
	}
}

static void BTSubscribePropertyTopic(void)
{
	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = PropertyNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c1);
}

static void PropertyAudioVolumeCallback(const Request *request, const Response *response)
{
	int volume = (int)response->data;
	int btVol = 0;

	hudi_bluetooth_volume_get(g_btMgr.handle, &btVol);
	hsvc_log(HSVC_LL_NOTICE, "Bt Module default volume %d", btVol);
	if (btVol != volume) {
		hudi_bluetooth_volume_set(g_btMgr.handle, volume);
	}
}

static int BTInitProperty(void)
{
	BTSubscribePropertyTopic();
	g_btMgr.propertyId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);

	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_GET_BT_PARAM;
	SAMGR_SendRequestSync((const Identity *)&g_btMgr.propertyId, &request, BTGetParamPropertyRequestCallback);
	return 0;
}

static void BTDeaultAudioVolumeInit(void)
{
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME;
	SAMGR_SendRequest((const Identity *)&g_btMgr.propertyId, &request, PropertyAudioVolumeCallback);
}

static void BTDeviceReconnectProc(void)
{
#if defined(CONFIG_HSVC_BT_HBT_USB)
	/*
	 * HBT_USB: hudi already enables the controller on attach / BT_STATE_ON before this runs.
	 * Persisted GET_BT_ONOFF often defaults to 0, which would rf_off the stack and race
	 * autoreconnect, pairing, and rf_apply (HFP RFCOMM re-register).
	 */
	hsvc_log(HSVC_LL_NOTICE, "%s: skipped for HBT_USB\n", __FUNCTION__);
	return;
#endif
	/* get property bt onoff value */
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_GET_BT_ONOFF;
	SAMGR_SendRequestSync((const Identity *)&g_btMgr.propertyId, &request, BTGetOnoffPropertyRequestCallback);
}

#ifdef __linux__
static int BTDtsUint32GetByIndex(const char *path, int index)
{
	int fd = open(path, O_RDONLY);
	int value = -1;
	if (fd >= 0)
	{
		lseek(fd, 4 * index, SEEK_SET);
		uint8_t buf[4];
		if (read(fd, buf, 4) != 4)
		{
			close(fd);
			return value;
		}
		close(fd);
		value = (buf[0] & 0xff) << 24 | (buf[1] & 0xff) << 16 | (buf[2] & 0xff) << 8 | (buf[3] & 0xff);
	}
	return value;
}

static int GetDtsString(const char *path, char *string, int size)
{
	int fd = open(path, O_RDONLY);

	if (fd >= 0) {
		read(fd, string, size);
		close(fd);
		return 0;
	}
	return -1;
}

static void BTGetExtioBacklightParam(int *pinNum)
{
	char btBacklightPath[] = {"/proc/device-tree/bluetooth/pinmux-lcd-backlight"};
	*pinNum = BTDtsUint32GetByIndex(btBacklightPath, 0);
}

static int BTGetI2SOMuteParam(int *pinNum, int *polor)
{
	char status[16] = {0};
	GetDtsString("/proc/device-tree/hcrtos/i2so/status", status, sizeof(status));
	if (!strcmp(status, "okay")) {
		*pinNum = BTDtsUint32GetByIndex("/proc/device-tree/hcrtos/i2so/pinmux-mute", 0);
		*polor = BTDtsUint32GetByIndex("/proc/device-tree/hcrtos/i2so/mute-polar", 0);
		return 0;
	} else {
		return -1;
	}
}

#else
static void BTGetExtioBacklightParam(int *pinNum)
{
	int np;
	np = fdt_node_probe_by_path("/hcrtos/bluetooth");
	if(np >= 0)
	{
		fdt_get_property_u_32_index(np, "pinmux-lcd-backlight", 0, pinNum);
	}
}

static int BTGetI2SOMuteParam(int *pinNum, int *polor)
{
	int np;
	np = fdt_node_probe_by_path("/hcrtos/i2so");
	if(np >= 0)
	{
		fdt_get_property_u_32_index(np, "pinmux-mute", 0, pinNum);
		fdt_get_property_u_32_index(np, "mute-polar", 0, polor);
		return 0;
	} else {
		return -1;
	}
}

#endif

static void BTSaveDeviceListIgnore(HsvcBtDeviceReq *req)
{
	pthread_mutex_lock(&g_btMgr.mutex);
	/* ignore device which was connnect , disconnect and ignore it */
	hudi_bluetooth_status_e sta;
	hudi_bluetooth_status_get(g_btMgr.handle, &sta);
	BtDeviceListItem *pos, *n ;
	hlist_for_each_entry_safe(pos, n, &g_btMgr.saveListHead, list) {
		if (!strncmp(req->name, pos->name, sizeof(pos->name)))
			break;
	}

	if (pos->status == HSVC_BT_DEVICE_STATUS_CONNECTED
		&& sta == HUDI_BLUETOOTH_STATUS_CONNECTED) {
		hudi_bluetooth_disconnect(g_btMgr.handle);
		hudi_bluetooth_ignore(g_btMgr.handle);
	} else if (sta == HUDI_BLUETOOTH_STATUS_DISCONNECTED) {
		hudi_bluetooth_ignore(g_btMgr.handle);
	}
	pthread_mutex_unlock(&g_btMgr.mutex);
}

static void BTSaveDeviceListItemDisconnect(void)
{
	BtDeviceListItem *node = BTSaveDeviceListGetDisconnItem();
	if (!node)
		return;

	pthread_mutex_lock(&g_btMgr.mutex);
	node->status = HSVC_BT_DEVICE_STATUS_DISCONNECTED;
	pthread_mutex_unlock(&g_btMgr.mutex);
	return;
}

static void BTDeviceRename(char *name)
{
	char localName[64] = {0};

	hudi_bluetooth_localname_get(g_btMgr.handle, localName);
	hsvc_log(HSVC_LL_NOTICE, "%s() %d BT name: %s, rename to %s\n", __func__, __LINE__, localName, name);

	if (strcmp(name, localName)) {
		hudi_bluetooth_localname_set(g_btMgr.handle, name);
	}
}


static void BTHidGetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;

	if (msgId == HSVC_PROPERTY_MSG_GET_DEV_NAME) {
		printf("%s resp : %s\n", __func__, (const char*)response->data);
		if (response->data) {
			memcpy(g_btMgr.hidProp.hidName, response->data, sizeof(g_btMgr.hidProp.hidName));
		} else {
			snprintf(g_btMgr.hidProp.hidName, sizeof(g_btMgr.hidProp.hidName), "%s", CONFIG_HSVC_NETMGR_AP_PREFIX);
		}
	} else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_DEVICE) {
		g_btMgr.hidProp.dev = (int)response->data;
	} else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_CHANNEL) {
		g_btMgr.hidProp.channel = (int)response->data;
	}
	return 0;
}

static int BTHidInitProp(void)
{
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_GET_DEV_NAME;
	SAMGR_SendRequestSync((const Identity*)&g_btMgr.propertyId, &request, BTHidGetPropertyCallback);
	memset(&request, 0, sizeof(request));
	request.msgId = HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_DEVICE;
	SAMGR_SendRequestSync((const Identity*)&g_btMgr.propertyId, &request, BTHidGetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_CHANNEL;
	SAMGR_SendRequestSync((const Identity*)&g_btMgr.propertyId, &request, BTHidGetPropertyCallback);

	return 0;
}

static int BTHidSetConfig(void)
{
	char name[32]= {0};

	BTHidInitProp();

	if (g_btMgr.hidProp.dev == HSVC_PROPERTY_CAST_HID_CTRL_DEVICE_TP) {
		hudi_bluetooth_hid_disc_set(g_btMgr.handle, HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI);
	} else {
		hudi_bluetooth_hid_disc_set(g_btMgr.handle, HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE);
	}

	hudi_bluetooth_hid_device_name_get(g_btMgr.handle, name);
	if(strcmp(name, g_btMgr.hidProp.hidName)) {
		hudi_bluetooth_hid_device_name_set(g_btMgr.handle, g_btMgr.hidProp.hidName);
	}
	hsvc_log(HSVC_LL_NOTICE, "%s BluetoothHidName: %s", __func__, g_btMgr.hidProp.hidName);

	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify;
	notify.notifyType = HSVC_BT_NOTIFY_HID_DEVICE_STATUS;
	notify.hidDevSta.status = 0;
	memcpy(notify.hidDevSta.name, g_btMgr.hidProp.hidName, sizeof(notify.hidDevSta.name));
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

	return 0;
}

static int BTHidInitService(void)
{
	char name[32]= {0};

#if defined(CONFIG_HSVC_BT_HBT_USB)
	if (BTHbtUsbIsClassicOnlyMode()) {
		g_btMgr.hidSvcInit = 0;
		g_btMgr.castHidId.serviceId = INVALID_INDEX;
		hsvc_log(HSVC_LL_NOTICE, "BTHidInitService: skip BLE HID in HBT USB classic_only mode\n");
		return 0;
	}
	if (g_btMgr.hidSvcInit) {
		hsvc_log(HSVC_LL_NOTICE, "%s: HID already init, skip duplicate hid_rf_on\n", __func__);
		return 0;
	}
#endif

	g_btMgr.castHidId.serviceId = INVALID_INDEX;

	BTHidInitProp();

#if !defined(CONFIG_HSVC_BT_HBT_USB)
	if (g_btMgr.hidSvcInit)
		return -1;
#endif
	if (g_btMgr.hidProp.dev == HSVC_PROPERTY_CAST_HID_CTRL_DEVICE_TP) {
		hudi_bluetooth_hid_disc_set(g_btMgr.handle, HUDI_BLUETOOTH_HID_DISC_TYPE_TP_MULTI);
	} else {
		hudi_bluetooth_hid_disc_set(g_btMgr.handle, HUDI_BLUETOOTH_HID_DISC_TYPE_KBD_MOUSE);
	}

	hudi_bluetooth_hid_device_name_get(g_btMgr.handle, name);
	if(strcmp(name, g_btMgr.hidProp.hidName)) {
		hudi_bluetooth_hid_device_name_set(g_btMgr.handle, g_btMgr.hidProp.hidName);
	}
	hsvc_log(HSVC_LL_NOTICE, "%s BluetoothHidName: %s", __func__, g_btMgr.hidProp.hidName);

	int ret = hudi_bluetooth_hid_rf_on(g_btMgr.handle);
	if (ret != 0) {
		hsvc_log(HSVC_LL_NOTICE, "BluetoothRf On error: %d", ret);
		g_btMgr.hidSvcInit = 0;
		return ret;
	}

	g_btMgr.hidSvcInit = 1;

	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify;
	notify.notifyType = HSVC_BT_NOTIFY_HID_DEVICE_STATUS;
	notify.hidDevSta.status = 0;
	memcpy(notify.hidDevSta.name, g_btMgr.hidProp.hidName, sizeof(notify.hidDevSta.name));
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

	return 0;
}

static int BTHidDeinitService(void)
{
	if (g_btMgr.hidSvcInit == 1) {
		g_btMgr.hidSvcInit = 0;
		/* close ble hid radio freq , phone can not inquiry it */
		hudi_bluetooth_hid_device_delete(g_btMgr.handle);
		hudi_bluetooth_hid_rf_off(g_btMgr.handle);
	}

	return 0;
}

#if defined(CONFIG_HSVC_BT_HBT_USB)
static void BTHidResetUsbRuntimeState(const char *reason)
{
	g_btMgr.hidSvcInit = 0;
	g_btMgr.castHidId.serviceId = INVALID_INDEX;
	hsvc_log(HSVC_LL_NOTICE, "USB BT detach: clear HID init state (%s)\n",
		reason ? reason : "unknown");
}
#endif

static int BTHidEventCallback(unsigned int type, char *data, unsigned int len)
{
	static uint32_t cb_seq;
	int ret;

	cb_seq++;
#if HSVC_BT_HID_TP_TRACE_ENABLE
	if (cb_seq <= 20U || (cb_seq % 25U) == 0U) {
		BT_HID_TP_TRACE_LOG(
			"[HID_TP_TRACE] bt_hid_cb#%u evt=%u len=%u hidSvcInit=%d handle=%p "
			"b[0..7]=%02X %02X %02X %02X %02X %02X %02X %02X\n",
			(unsigned)cb_seq, type, len, (int)g_btMgr.hidSvcInit, (void *)g_btMgr.handle,
			(unsigned)(len > 0 ? (uint8_t)data[0] : 0),
			(unsigned)(len > 1 ? (uint8_t)data[1] : 0),
			(unsigned)(len > 2 ? (uint8_t)data[2] : 0),
			(unsigned)(len > 3 ? (uint8_t)data[3] : 0),
			(unsigned)(len > 4 ? (uint8_t)data[4] : 0),
			(unsigned)(len > 5 ? (uint8_t)data[5] : 0),
			(unsigned)(len > 6 ? (uint8_t)data[6] : 0),
			(unsigned)(len > 7 ? (uint8_t)data[7] : 0));
	}
#endif
	ret = hudi_bluetooth_hid_message_set_async(g_btMgr.handle, (uint8_t*)data, len);

#if HSVC_BT_HID_TP_TRACE_ENABLE
	if (cb_seq <= 20U || (cb_seq % 25U) == 0U) {
		BT_HID_TP_TRACE_LOG(
			"[HID_TP_TRACE] bt_hid_cb#%u hid_message_set ret=%d\n",
			(unsigned)cb_seq, ret);
	}
#endif
#if 0
	printf("\n HID report:");
	for(int i= 0; i < len; i++)
	{
		printf(" %02x", (uint8_t)data[i]);
	}
	printf("\n");
#endif
	return (ret == 0) ? 0 : -1;
}


static int BTHidStartService(int svcType)
{
	Request request = { 0 };
	HsvcCastHidStartServiceReq *svcReq = NULL;
	svcReq = (HsvcCastHidStartServiceReq *)malloc(sizeof(HsvcCastHidStartServiceReq));
	if (!svcReq)
		return -1;

	if (g_btMgr.castHidId.serviceId == INVALID_INDEX) {
		g_btMgr.castHidId = SAMGR_GetIdentity(HSVC_CAST_HID_SERVICE, NULL);
	}

	svcReq->svc = svcType;
	svcReq->channel = HSVC_CAST_HID_CHANNEL_BLE;
	svcReq->evtCallback = BTHidEventCallback;

	request.msgId = HSVC_CAST_HID_MSG_START_SERVICE;
	request.data = (void *)svcReq;
	request.len = sizeof(*svcReq);
	SAMGR_SendRequestSync((const Identity*)&g_btMgr.castHidId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}


static int BTHidStopService(void)
{
	if (g_btMgr.castHidId.serviceId == INVALID_INDEX)
		return -1;

	Request request = { 0 };
	/* disconnect phone connect and connect it need to manual pair
	 * or disconnect phone connect */
	// hudi_bluetooth_hid_device_disconnect(g_btMgr.handle);

	request.msgId = HSVC_CAST_HID_MSG_STOP_SERVICE;
	SAMGR_SendRequestSync((const Identity*)&g_btMgr.castHidId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}


static const char *musicLyric;
static const char *musicName;
static const char *musicAlbum;
static hudi_bluetooth_music_track_detials_t *g_btMusicTrackCache;

static void BtMusicTrackCacheClear(void)
{
	pthread_mutex_lock(&g_btMgr.mutex);
	if (g_btMusicTrackCache) {
		free(g_btMusicTrackCache);
		g_btMusicTrackCache = NULL;
	}
	musicLyric = NULL;
	musicName = NULL;
	musicAlbum = NULL;
	pthread_mutex_unlock(&g_btMgr.mutex);
}

static int BtMusicTrackCacheUpdate(hudi_bluetooth_music_track_detials_t *src)
{
	size_t cache_size;
	hudi_bluetooth_music_track_detials_t *copy;

	if (!src || src->total_len == 0 ||
	    src->lyric_offset >= src->total_len ||
	    src->name_offset >= src->total_len ||
	    src->album_offset >= src->total_len) {
		return -1;
	}

	cache_size = sizeof(hudi_bluetooth_music_track_detials_t) + src->total_len;
	copy = (hudi_bluetooth_music_track_detials_t *)malloc(cache_size);
	if (!copy)
		return -1;
	memcpy(copy, src, cache_size);

	pthread_mutex_lock(&g_btMgr.mutex);
	if (g_btMusicTrackCache)
		free(g_btMusicTrackCache);
	g_btMusicTrackCache = copy;
	musicLyric = &g_btMusicTrackCache->str[g_btMusicTrackCache->lyric_offset];
	musicName = &g_btMusicTrackCache->str[g_btMusicTrackCache->name_offset];
	musicAlbum = &g_btMusicTrackCache->str[g_btMusicTrackCache->album_offset];
	pthread_mutex_unlock(&g_btMgr.mutex);
	return 0;
}

static void BtPublishMusicInfoUpdated(void)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = {0};

	notify.notifyType = HSVC_BT_NOTIFY_MUSIC_INFO_UPDATED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static int BTEventCallBack(hudi_handle handle, unsigned int event, void *arg, void *user_data)
{
	int ret = -1;
	int mode = 0;
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = {0};

	if (handle != g_btMgr.handle)
	{
		hsvc_log(HSVC_LL_ERROR, "Hudi handle not match\n");
		return ret;
	}
	hsvc_log(HSVC_LL_DEBUG, "%s event: %d\n",__func__, event);

	switch (event) {
	case HUDI_BLUETOOTH_EVT_CONNECT_RES: {
		hudi_bluetooth_device_t *res = (hudi_bluetooth_device_t *)arg;
		/* remove inquriy list device */
		BTInquiryDeviceListItemRemove(res);
		/* new device add into save device list */
		BTSaveDeviceListItemAdd(res);
		notify.notifyType = HSVC_BT_NOTIFY_CONNECT_RES;
		notify.deviceItem.status = HSVC_BT_DEVICE_STATUS_CONNECTED;
		memcpy(notify.deviceItem.name, res->name, sizeof(res->name));
		memcpy(notify.deviceItem.mac, res->mac, sizeof(res->mac));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		BTSetVideoDelayPropertyRequest();
		hsvc_log(HSVC_LL_NOTICE, "HUDI_BLUETOOTH_EVENT_CONNECT_RES\n");
		break;
	}

	case HUDI_BLUETOOTH_EVT_DISCONNECT_RES: {
		/* from save list get conneceted device , update this item */
		BTSaveDeviceListItemDisconnect();
		BtMusicTrackCacheClear();
		notify.notifyType = HSVC_BT_NOTIFY_DISCONNECT_RES;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		BTVideoDelayMsZero();
		hsvc_log(HSVC_LL_NOTICE, "HUDI_BLUETOOTH_EVENT_DISCONNECT_RES\n");
		break;
	}

	case HUDI_BLUETOOTH_EVT_DEV_STATUS_CONNECTED: {
		notify.notifyType = HSVC_BT_NOTIFY_DEV_STATUS_CONNECTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HUDI_BLUETOOTH_EVT_DEV_STATUS_DISCONNECTED: {
		notify.notifyType = HSVC_BT_NOTIFY_DEV_STATUS_DISCONNECTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HUDI_BLUETOOTH_EVT_INQUIRY_COMPLETE: {
		notify.notifyType = HSVC_BT_NOTIFY_INQUIRY_COMPLETE;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HUDI_BLUETOOTH_EVT_INQUIRY_RES: {
		hudi_bluetooth_device_t *inqRes = (hudi_bluetooth_device_t *)arg;
		hsvc_log(HSVC_LL_NOTICE, "InquriyDevice:%s", inqRes->name);
		if (StrIsSpace(inqRes->name))
			break;

		if (BTInquiryDeviceListItemAddTail(inqRes))
			break;

		int index = g_btMgr.numInqDevice - 1;
		notify.notifyType = HSVC_BT_NOTIFY_INQUIRY_RES;
		notify.deviceItem.index = index;
		memcpy(notify.deviceItem.name, inqRes->name, sizeof(inqRes->name));
		memcpy(notify.deviceItem.mac, inqRes->mac, sizeof(inqRes->mac));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HUDI_BLUETOOTH_EVT_INPUT_EVENT: {
		hudi_bluetooth_input_event_t *inputEvent = (hudi_bluetooth_input_event_t *)arg;
		notify.notifyType = HSVC_BT_NOTIFY_INPUT_EVENT;
		notify.inputEvent.type = inputEvent->type;
		notify.inputEvent.code = inputEvent->code;
		notify.inputEvent.value = inputEvent->value;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HUDI_BLUETOOTH_EVT_GPI_STATUS: {
		hudi_bluetooth_extio_input_t *extioInput = (hudi_bluetooth_extio_input_t *)arg;
		notify.notifyType = HSVC_BT_NOTIFY_GPIO_INPUT_STATUS;
		notify.extioItem.extio = extioInput->pinpad;
		notify.extioItem.value = extioInput->value;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HUDI_BLUETOOTH_EVT_BT_ADC_VOLTAGE: {
		hudi_bluetooth_adc_voltage_t *av = (hudi_bluetooth_adc_voltage_t *)arg;
		notify.notifyType = HSVC_BT_NOTIFY_BT_ADC_VOLTAGE;
		notify.btAdcVoltage.adc_pin = av->adc_pin;
		notify.btAdcVoltage.voltage_mv = av->voltage_mv;
		notify.btAdcVoltage.dts_map_code = av->dts_map_code;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HUDI_BLUETOOTH_EVT_DEV_STATUS_ACTIVE: {
		pthread_mutex_lock(&g_btMgr.mutex);
		g_btMgr.isReady = true;

		if (g_btMgr.config.name[0] != '\0') {
			BTDeviceRename(g_btMgr.config.name);
#if !defined(CONFIG_HSVC_BT_HBT_USB)
			hudi_bluetooth_rf_on(g_btMgr.handle);
#endif
		}
#if defined(CONFIG_HSVC_BT_HBT_USB)
		/* rf_apply (via rf_on) must run whenever adapter is ON; do not gate on name. */
		(void)hudi_bluetooth_rf_on(g_btMgr.handle);
#endif
		pthread_mutex_unlock(&g_btMgr.mutex);
#if defined(CONFIG_HSVC_BT_HBT_USB)
		{
			int hid_ret = BTHidInitService();
			BT_HID_TRACE_LOG(HSVC_LL_NOTICE,
				"[BT_HID_TRACE] auto hid init after bt active: ret=%d hidSvcInit=%d",
				hid_ret, (int)g_btMgr.hidSvcInit);
		}
#endif

		hudi_bluetooth_mac_addr_get(g_btMgr.handle, g_btMgr.mac);
		hudi_bluetooth_firmware_ver_get(g_btMgr.handle, g_btMgr.version);

		notify.notifyType = HSVC_BT_NOTIFY_DEV_STATUS_ACTIVE;
		memcpy(notify.info.mac, g_btMgr.mac, sizeof(notify.info.mac));
		memcpy(notify.info.name, g_btMgr.config.name, sizeof(notify.info.name));
		memcpy(notify.info.version, g_btMgr.version, sizeof(notify.info.version));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HUDI_BLUETOOTH_EVT_SPP_CONNECTED: {
		hsvc_log(HSVC_LL_NOTICE, "%s() %d SPP Connected\n", __func__, __LINE__);
		hudi_bluetooth_spp_packet_t *packet = (hudi_bluetooth_spp_packet_t*)arg;
		if (packet && packet->len > 0) {
#if 0
			for (int i = 0; i < packet->len; i ++) {
				hsvc_log(HSVC_LL_NOTICE, "%.2X", (unsigned char)packet->data[i]);
			}
			hsvc_log(HSVC_LL_NOTICE, "\n");
#endif
			if (packet->len > sizeof(notify.sppUuid.uuid)) {
				hsvc_log(HSVC_LL_NOTICE, "packet len is larger than uuid.\n");
			} else {
				memcpy(notify.sppUuid.uuid, packet->data, packet->len);
				notify.sppUuid.length = packet->len;
			}
		}

		BTSppUuidSet(notify.sppUuid);
		notify.notifyType = HSVC_BT_NOTIFY_SPP_CONNECTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HUDI_BLUETOOTH_EVT_SPP_DISCONNECT: {
		hsvc_log(HSVC_LL_NOTICE, "%s() %d SPP Disconnect\n", __func__, __LINE__);
		BTSppConnectedSet(false);
		notify.notifyType = HSVC_BT_NOTIFY_SPP_DISCONNECT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HUDI_BLUETOOTH_EVT_SPP_RX_PACKET: {
		hudi_bluetooth_spp_packet_t *packet = (hudi_bluetooth_spp_packet_t *)arg;
		if (g_btMgr.sppRxPacket)
			g_btMgr.sppRxPacket(packet->data, packet->len);
		else
			hsvc_log(HSVC_LL_ERROR, "%s() %d NO SPP Rx packet function\n", __func__, __LINE__);
		break;
	}

	case HUDI_BLUETOOTH_EVT_HID_DEVICE_STATUS: {
		hudi_bluetooth_hid_device_status_e devSta = (hudi_bluetooth_hid_device_status_e)arg;
		hsvc_log(HSVC_LL_NOTICE, "EVT_HID_DEVICE_STATUS, devSta:%d \n", devSta);
		notify.notifyType = HSVC_BT_NOTIFY_HID_DEVICE_STATUS;
		notify.hidDevSta.status = devSta;
		memcpy(notify.hidDevSta.name, g_btMgr.hidProp.hidName, sizeof(notify.hidDevSta.name));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

#if defined(CONFIG_HSVC_BT_HBT_USB)
	case HUDI_BLUETOOTH_EVT_HID_BLE_SERVICE_READY: {
		pthread_mutex_lock(&g_btMgr.mutex);
		g_btMgr.hidSvcInit = 1;
		pthread_mutex_unlock(&g_btMgr.mutex);
		hsvc_log(HSVC_LL_NOTICE, "%s: EVT_HID_BLE_SERVICE_READY (HID stack advertising/descriptor OK)\n", __func__);
		break;
	}

	case HUDI_BLUETOOTH_EVT_HID_TOUCH_READY: {
		hsvc_log(HSVC_LL_NOTICE, "%s: EVT_HID_TOUCH_READY ???? ?????\n", __func__);
		notify.notifyType = HSVC_BT_NOTIFY_HID_TOUCH_READY;
		memcpy(notify.hidDevSta.name, g_btMgr.hidProp.hidName, sizeof(notify.hidDevSta.name));
		notify.hidDevSta.status = (int)HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

#endif

	case HUDI_BLUETOOTH_EVT_MUSIC_TRACKS_UPDATE: {
		hudi_bluetooth_music_track_detials_t *pMusicTrack = (hudi_bluetooth_music_track_detials_t *)arg;

		if (pMusicTrack == NULL) {
			hsvc_log(HSVC_LL_ERROR, "%s: music track detail is NULL\n", __func__);
			break;
		}

		if (BtMusicTrackCacheUpdate(pMusicTrack) != 0) {
			hsvc_log(HSVC_LL_ERROR,
				 "%s: invalid music track param, total_len=%zu, lyric_offset=%zu\n",
				 __func__, pMusicTrack->total_len, pMusicTrack->lyric_offset);
			free(pMusicTrack);
			break;
		}

		hsvc_log(HSVC_LL_NOTICE, "%s: music track updated, duration=%" PRIu16 " ms\n",
			 __func__, pMusicTrack->duration);
		free(pMusicTrack);
		BtPublishMusicInfoUpdated();
		break;
	}

	case HUDI_BLUETOOTH_EVT_CALL_STATUS_UPDATE: {
		int call_status = (int)(uintptr_t)arg;
		hsvc_log(HSVC_LL_NOTICE, "%s() %d CALL STATUS UPDATE\n", __func__, __LINE__);
		notify.notifyType = HSVC_BT_NOTIFY_CALL_STATUS_UPDATE;
		notify.callStatus = call_status;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HUDI_BLUETOOTH_EVT_BT_ON_STAT_UPDATE: {
		unsigned int v = (unsigned int)(uintptr_t)arg;
		BtPublishOnStatUpdate(v);
		break;
	}
	case HUDI_BLUETOOTH_EVT_CONNECT_STATUS_UPDATE: {
		unsigned int status = (unsigned int)(uintptr_t)arg;
		BtPublishConnectStatusUpdate(status);
		break;
	}
	case HUDI_BLUETOOTH_EVT_A2DP_STATUS_UPDATE: {
		uintptr_t a2dp_status = (uintptr_t)arg;
		bool has_music_cache = false;

		hsvc_log(HSVC_LL_NOTICE, "%s() %d A2DP STATUS UPDATE status=%" PRIuPTR "\n",
			 __func__, __LINE__, a2dp_status);
		notify.notifyType = HSVC_BT_NOTIFY_A2DP_STATUS_UPDATE;
		notify.a2dpStatus = a2dp_status;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

		if (a2dp_status == (uintptr_t)HUDI_BLUETOOTH_A2DP_STATUS_STREAMING) {
			pthread_mutex_lock(&g_btMgr.mutex);
			has_music_cache = g_btMusicTrackCache != NULL;
			pthread_mutex_unlock(&g_btMgr.mutex);
			if (has_music_cache)
				BtPublishMusicInfoUpdated();
		}
		break;
	}
	case HUDI_BLUETOOTH_EVT_DATE_TIME_UPDATE:
		hsvc_log(HSVC_LL_NOTICE, "%s() %d A2DP STATUS UPDATE\n", __func__, __LINE__);
		notify.notifyType = HSVC_BT_NOTIFY_TIME_UPDATE;
		notify.time = *((HsvcBtGetDateTimeResp*)arg);
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case HUDI_BLUETOOTH_EVT_SOC_DATE_TIME_UPDATE:
		hsvc_log(HSVC_LL_NOTICE, "%s() %d SOC TIME UPDATE\n", __func__, __LINE__);
		notify.notifyType = HSVC_BT_NOTIFY_SOC_TIME_UPDATE;
		notify.time = *((HsvcBtGetDateTimeResp*)arg);
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case HUDI_BLUETOOTH_EVT_CALLING_SCO_STATUS_UPDATE:
		hsvc_log(HSVC_LL_NOTICE, "%s() %d CALLING SCO STATUS UPDATE\n", __func__, __LINE__);
		notify.notifyType = HSVC_BT_NOTIFY_CALLING_SCO_STATUS;
		notify.scoStatus = (uintptr_t)arg;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	case HUDI_BLUETOOTH_EVT_EBIKE_SIF_UPDATE: {
		hudi_bluetooth_ebike_sif_t *sif = (hudi_bluetooth_ebike_sif_t *)arg;
		if (!sif) {
			break;
		}

		notify.notifyType = HSVC_BT_NOTIFY_EBIKE_METER_STATUS_UPDATE;
		notify.ebikeMeterStatus.device_no = sif->device_no;
		notify.ebikeMeterStatus.seq_code = sif->seq_code;
		notify.ebikeMeterStatus.P = sif->P;
		notify.ebikeMeterStatus.ride_mode = sif->ride_mode;
		notify.ebikeMeterStatus.side_bracket = sif->side_bracket;
		notify.ebikeMeterStatus.pass_protectiont = sif->pass_protectiont;
		notify.ebikeMeterStatus.speed_limiting = sif->speed_limiting;
		notify.ebikeMeterStatus.is_charging = sif->is_charging;
		notify.ebikeMeterStatus.overspeed = sif->overspeed;
		notify.ebikeMeterStatus.motor_phase_loss = sif->motor_phase_loss;
		notify.ebikeMeterStatus.boost = sif->boost;
		notify.ebikeMeterStatus.cruise = sif->cruise;
		notify.ebikeMeterStatus.undervoltage_protection = sif->undervoltage_protection;
		notify.ebikeMeterStatus.controller_failure = sif->controller_failure;
		notify.ebikeMeterStatus.handle_failure = sif->handle_failure;
		notify.ebikeMeterStatus.hall_fault = sif->hall_fault;
		notify.ebikeMeterStatus.push_cart_sign_6km = sif->push_cart_sign_6km;
		notify.ebikeMeterStatus.frequency_conversion = sif->frequency_conversion;
		notify.ebikeMeterStatus.anti_flying_vehicle_protection = sif->anti_flying_vehicle_protection;
		notify.ebikeMeterStatus.move_charging = sif->move_charging;
		notify.ebikeMeterStatus.controller_protection = sif->controller_protection;
		notify.ebikeMeterStatus.brake = sif->brake;
		notify.ebikeMeterStatus.motor_working = sif->motor_working;
		notify.ebikeMeterStatus.speed_gear = sif->speed_gear;
		notify.ebikeMeterStatus.speed_limit = sif->speed_limit;
		notify.ebikeMeterStatus.electronic_brake = sif->electronic_brake;
		notify.ebikeMeterStatus.reverse_sitter = sif->reverse_sitter;
		notify.ebikeMeterStatus.locked_rotor_protection = sif->locked_rotor_protection;
		notify.ebikeMeterStatus.overcurrent_protection = sif->overcurrent_protection;
		notify.ebikeMeterStatus.enable_ekk_standby_power_supply = sif->enable_ekk_standby_power_supply;
		notify.ebikeMeterStatus.speed_protocol = sif->speed_protocol;
		notify.ebikeMeterStatus.enable_push_to_talk = sif->enable_push_to_talk;
		notify.ebikeMeterStatus.current_mark_70 = sif->current_mark_70;
		notify.ebikeMeterStatus.cloud_powered = sif->cloud_powered;
		notify.ebikeMeterStatus.electric_current = sif->electric_current;
		notify.ebikeMeterStatus.speed_V = sif->speed_V;
		notify.ebikeMeterStatus.battery_percent = sif->battery_percent;
		notify.ebikeMeterStatus.battery_type = sif->battery_type;
		notify.ebikeMeterStatus.electric_percent = sif->electric_percent;
		notify.ebikeMeterStatus.V36 = sif->V36;
		notify.ebikeMeterStatus.V48 = sif->V48;
		notify.ebikeMeterStatus.V60 = sif->V60;
		notify.ebikeMeterStatus.V64 = sif->V64;
		notify.ebikeMeterStatus.V72 = sif->V72;
		notify.ebikeMeterStatus.V80 = sif->V80;
		notify.ebikeMeterStatus.V84 = sif->V84;
		notify.ebikeMeterStatus.V96 = sif->V96;
		notify.ebikeMeterStatus.V108 = sif->V108;
		notify.ebikeMeterStatus.time_minute = sif->time_minute;
		notify.ebikeMeterStatus.time_minute_has = sif->time_minute_has;
		notify.ebikeMeterStatus.time_hour = sif->time_hour;
		notify.ebikeMeterStatus.time_hour_has = sif->time_hour_has;
		notify.ebikeMeterStatus.circumscribed_hall = sif->circumscribed_hall;
		notify.ebikeMeterStatus.sif_left_turn = sif->sif_left_turn;
		notify.ebikeMeterStatus.sif_right_turn = sif->sif_right_turn;
		notify.ebikeMeterStatus.mode = sif->mode;
		notify.ebikeMeterStatus.brake_failure = sif->brake_failure;
		notify.ebikeMeterStatus.hibernate = sif->hibernate;
		notify.ebikeMeterStatus.double_battery = sif->double_battery;
		notify.ebikeMeterStatus.tire_pressure = sif->tire_pressure;
		notify.ebikeMeterStatus.cushion = sif->cushion;
		notify.ebikeMeterStatus.battery_over_vol = sif->battery_over_vol;
		notify.ebikeMeterStatus.battery_over_cur = sif->battery_over_cur;
		notify.ebikeMeterStatus.battery_over_temp = sif->battery_over_temp;
		notify.ebikeMeterStatus.battery_vol_type = sif->battery_vol_type;
		notify.ebikeMeterStatus.battery_vol = sif->battery_vol;
		notify.ebikeMeterStatus.cur_mileage = sif->cur_mileage;
		notify.ebikeMeterStatus.total_mileage = sif->total_mileage;
		hsvc_log(HSVC_LL_NOTICE, "[EBIKE][HSVC] got 0x50 meter: speed=%u battery=%d gear=%d\n",
			(unsigned int)notify.ebikeMeterStatus.speed_V,
			(int)notify.ebikeMeterStatus.battery_percent,
			(int)notify.ebikeMeterStatus.speed_gear);
		BTEbikeMeterStatusSet(&notify.ebikeMeterStatus);
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HUDI_BLUETOOTH_EVT_EBIKE_LED_STATUS_UPDATE: {
		hudi_bluetooth_ebike_led_status_t *led = (hudi_bluetooth_ebike_led_status_t *)arg;
		if (!led) {
			break;
		}

		notify.notifyType = HSVC_BT_NOTIFY_EBIKE_LED_STATUS_UPDATE;
		notify.ebikeLedStatus.left_turn_Signal = led->left_turn_Signal;
		notify.ebikeLedStatus.right_turn_Signal = led->right_turn_Signal;
		notify.ebikeLedStatus.Headlight = led->Headlight;
		notify.ebikeLedStatus.Position_Light = led->Position_Light;
		notify.ebikeLedStatus.low_beam = led->low_beam;
		hsvc_log(HSVC_LL_NOTICE, "[EBIKE][HSVC] got 0x51 led: L=%u R=%u head=%u\n",
			(unsigned int)notify.ebikeLedStatus.left_turn_Signal,
			(unsigned int)notify.ebikeLedStatus.right_turn_Signal,
			(unsigned int)notify.ebikeLedStatus.Headlight);
		BTEbikeLedStatusSet(&notify.ebikeLedStatus);
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HUDI_BLUETOOTH_EVT_INQUIRING:
	case HUDI_BLUETOOTH_EVT_CONNECT_TIMEOUT:
	case HUDI_BLUETOOTH_EVT_RECONNECTING:
	case HUDI_BLUETOOTH_EVT_RECONNECTED:

	default :
		break;

	}

	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_BT_SERVICE;
}

#if defined(CONFIG_HSVC_BT_HBT_USB)
static int BtUsbHotplugSysnotifyCb(unsigned long event_type, void *dev, void *user_data);
static void BTUsbHotplugRegisterOnce(void);
#endif

static pthread_mutex_t g_btKeyMusicMutex = PTHREAD_MUTEX_INITIALIZER;
static int g_btKeyMusicBusy = 0;

static void *BtKeyMusicTask(void *arg)
{
	(void)arg;

	if (g_btMgr.handle != NULL)
		(void)hudi_bluetooth_key_music(g_btMgr.handle);

	pthread_mutex_lock(&g_btKeyMusicMutex);
	g_btKeyMusicBusy = 0;
	pthread_mutex_unlock(&g_btKeyMusicMutex);
	return NULL;
}

int hsvc_bt_key_music_event(void)
{
	pthread_t tid;
	int ret;

	pthread_mutex_lock(&g_btKeyMusicMutex);
	if (g_btKeyMusicBusy) {
		pthread_mutex_unlock(&g_btKeyMusicMutex);
		return 0;
	}
	g_btKeyMusicBusy = 1;
	pthread_mutex_unlock(&g_btKeyMusicMutex);

	ret = pthread_create(&tid, NULL, BtKeyMusicTask, NULL);
	if (ret != 0) {
		pthread_mutex_lock(&g_btKeyMusicMutex);
		g_btKeyMusicBusy = 0;
		pthread_mutex_unlock(&g_btKeyMusicMutex);
		return -1;
	}
	pthread_detach(tid);
	return 0;
}
#if defined(CONFIG_HSVC_BT_AC6966YY)
/* [BOOT-TIME 优化]（仅 AC6966YY，宏框住）固件版本读取仅为诊断日志：
 * 模组未就绪时这条同步 UART 命令吃满 200ms 应答超时且挤占初始化阶段
 * 总线，移出服务初始化路径，延迟到后台线程读取打印（8s，避开 FM 场景
 * 激活期的命令竞争）。服务缓存的 g_btMgr.version 由 GET_INFO_NAME 请求
 * 路径照常填充，设置页版本显示不受影响。 */
static void *BTDeferFwVersionReadTask(void *arg)
{
	char btVersion[32] = {0};

	(void)arg;
	usleep(8000 * 1000);
	if (g_btMgr.handle) {
		hudi_bluetooth_firmware_ver_get(g_btMgr.handle, btVersion);
		btVersion[31] = '\0';
		hsvc_log(HSVC_LL_NOTICE, "BTFirmwareVersion(deferred): %s", btVersion);
	}
	return NULL;
}
static void BTDeferFwVersionRead(void)
{
	pthread_t tid;
	pthread_attr_t attr;

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x1000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, BTDeferFwVersionReadTask, NULL) != 0) {
		char btVersion[32] = {0};

		/* 线程创建失败兜底：退化为原同步读取 */
		hudi_bluetooth_firmware_ver_get(g_btMgr.handle, btVersion);
		btVersion[31] = '\0';
		hsvc_log(HSVC_LL_NOTICE, "BTFirmwareVersion: %s", btVersion);
	}
	pthread_attr_destroy(&attr);
}
#endif

static BOOL BTServiceInitializeCore(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	/* add hsvc bt topic , other hsvc need subscribe topic
	 * bt connect / discon Publish by this topic */
	Topic topic = TOPIC_HSVC_BT_NOTIFY;

	int ret = hudi_bluetooth_open(&g_btMgr.handle);
	if (ret < 0) {
		g_btMgr.handle = NULL;
		hsvc_log(HSVC_LL_NOTICE,"Hsvc init error\n");
		return false;
	}

#if defined(CONFIG_HSVC_BT_HBT_USB)
	SAMGR_AddTopic(&topic);
	INIT_HLIST_HEAD(&g_btMgr.inqListHead);
	INIT_HLIST_HEAD(&g_btMgr.saveListHead);
	pthread_mutex_init(&g_btMgr.mutex, NULL);
	hudi_bluetooth_event_register_by_mode(g_btMgr.handle, BTEventCallBack, NULL, HUDI_BLUETOOTH_EVENT_NO_UART_POLL);
#endif

	ret = -1;
#ifdef CONFIG_HSVC_BT_AC6956CGX
	ret = hudi_bluetooth_ac6956cgx_attach(g_btMgr.handle);
#elif defined(CONFIG_HSVC_BT_AC6955FGX)
	ret = hudi_bluetooth_ac6955fgx_attach(g_btMgr.handle);
#elif defined(CONFIG_HSVC_BT_AC632GX)
	ret = hudi_bluetooth_ac632gx_attach(g_btMgr.handle);
#elif defined(CONFIG_HSVC_BT_AB5301)
	ret = hudi_bluetooth_ab5301_attach(g_btMgr.handle);
#elif defined(CONFIG_HSVC_BT_AC695GX)
	ret = hudi_bluetooth_ac695_attach(g_btMgr.handle);
#elif defined(CONFIG_HSVC_BT_AC6951C)
	ret = hudi_bluetooth_ac6951c_attach(g_btMgr.handle);
#elif defined(CONFIG_HSVC_BT_AB5602)
	ret = hudi_bluetooth_ab5602_attach(g_btMgr.handle);
#elif defined(CONFIG_HSVC_BT_AC6966YY)
	ret = hudi_bluetooth_ac6966yy_attach(g_btMgr.handle);
#elif defined(CONFIG_HSVC_BT_AC6956FGX)
	ret = hudi_bluetooth_ac6956fgx_attach(g_btMgr.handle);
#elif defined(CONFIG_HSVC_BT_AC6966B)
	ret = hudi_bluetooth_ac6966b_attach(g_btMgr.handle);
#elif defined(CONFIG_HSVC_BT_HBT_USB)
	ret = hudi_bluetooth_hbt_usb_attach(g_btMgr.handle);
#endif

	if (ret < 0) {
		hudi_bluetooth_close(g_btMgr.handle);
		g_btMgr.handle = NULL;
		hsvc_log(HSVC_LL_NOTICE,"hudi attach error\n");
		return false;
	}

#if !defined(CONFIG_HSVC_BT_HBT_USB)
	hudi_bluetooth_event_register(g_btMgr.handle, BTEventCallBack, NULL);
	
	SAMGR_AddTopic(&topic);
	INIT_HLIST_HEAD(&g_btMgr.inqListHead);
	INIT_HLIST_HEAD(&g_btMgr.saveListHead);
	pthread_mutex_init(&g_btMgr.mutex, NULL);
	#ifndef CONFIG_HSVC_BT_AC6966B
	hudi_bluetooth_rf_off(g_btMgr.handle);
	#endif
#else
	/* HBT_USB: hudi_bluetooth_rf_off() -> bt_adapter_disable(). Calling it here would
	 * shut down the stack immediately after hudi_bluetooth_hbt_usb_attach() enabled it,
	 * while profile/async work is still pending -> controller CHECK(readable) crashes. */	
#endif
	BTInitProperty();
	BTDeaultAudioVolumeInit();
	BTDeviceReconnectProc();
#if defined(CONFIG_HSVC_BT_AC6966YY)
	/* [BOOT-TIME 优化]（仅 AC6966YY，宏框住）见上方 BTDeferFwVersionRead 注释 */
	BTDeferFwVersionRead();
#else
	{
		char btVersion[32] = {0};

		hudi_bluetooth_firmware_ver_get(g_btMgr.handle, btVersion);
		btVersion[31] = '\0';
		hsvc_log(HSVC_LL_NOTICE, "BTFirmwareVersion: %s", btVersion);
	}
#endif
#ifdef CONFIG_HSVC_BT_AC6966B
	usleep(200000);
	hudi_bluetooth_power_on(g_btMgr.handle);

	usleep(200000);
	hudi_bluetooth_mute_set(g_btMgr.handle, 0);
#endif
#if defined(CONFIG_HSVC_BT_HBT_USB)
	g_btHbtUsbHalReady = true;
#endif
	return TRUE;
}

#if defined(CONFIG_HSVC_BT_HBT_USB)
static BOOL BTServiceTryInitialize(void)
{
	BOOL ret = FALSE;

	pthread_mutex_lock(&g_btInitLock);
	if (!g_btInitStarted) {
		g_btInitStarted = true;
		pthread_mutex_unlock(&g_btInitLock);
		Identity identity = {0};
		ret = BTServiceInitializeCore(NULL, identity);
		if (!ret) {
			pthread_mutex_lock(&g_btInitLock);
			g_btInitStarted = false;
			pthread_mutex_unlock(&g_btInitLock);
		}
		return ret;
	}
	pthread_mutex_unlock(&g_btInitLock);
	hsvc_log(HSVC_LL_NOTICE, "bt init skipped: already initialized or initializing\n");

	return g_btMgr.handle ? TRUE : FALSE;
}

static void BTPostAsyncTryInitialize(void)
{
	Identity id = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	Request request = {0};

	if (id.serviceId == INVALID_INDEX) {
		hsvc_log(HSVC_LL_WARNING, "bt init wait: get bt identity failed\n");
		return;
	}

	request.msgId = HSVC_BT_MSG_INTERNAL_TRY_INIT_ASYNC;
	if (SAMGR_SendRequest((const Identity *)&id, &request, NULL) != 0)
		hsvc_log(HSVC_LL_WARNING, "bt init wait: post async init message failed\n");
}

static void BTPostAsyncUsbBtDisconnectDetach(void)
{
	Identity id = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	Request request = { 0 };

	if (id.serviceId == INVALID_INDEX) {
		hsvc_log(HSVC_LL_WARNING, "USB BT detach: get bt identity failed\n");
		return;
	}

	request.msgId = HSVC_BT_MSG_INTERNAL_USB_BT_DISCONNECT_DETACH;
	if (SAMGR_SendRequest((const Identity *)&id, &request, NULL) != 0) {
		hsvc_log(HSVC_LL_WARNING, "USB BT detach: post async power_off message failed\n");
		return;
	}
}

static void BTPostAsyncUsbBtConnectAttach(void)
{
	Identity id = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	Request request = { 0 };

	if (id.serviceId == INVALID_INDEX) {
		hsvc_log(HSVC_LL_WARNING, "USB BT attach: get bt identity failed\n");
		return;
	}

	request.msgId = HSVC_BT_MSG_INTERNAL_USB_BT_CONNECT_ATTACH;
	if (SAMGR_SendRequest((const Identity *)&id, &request, NULL) != 0)
		hsvc_log(HSVC_LL_WARNING, "USB BT attach: post async attach message failed\n");
}

static void BTPostAsyncUsbBtStartForPresentDevice(const char *reason)
{
#if HSVC_BT_HBT_USB_REQUIRE_HOSTAP_READY
	if (!g_btNetMgrHostapReady) {
		g_btUsbHbtInitPendingAfterHostap = true;
		hsvc_log(HSVC_LL_NOTICE,
			"USB BT hotplug: %s before hostapd ready, defer stack init until netmgr notify\n",
			reason ? reason : "CONNECT");
		return;
	}
#endif

	if (!g_btMgr.handle) {
		BTPostAsyncTryInitialize();
	} else if (!g_btHbtUsbHalReady) {
		BTPostAsyncUsbBtConnectAttach();
	}
}

static int BtUsbHotplugSysnotifyCb(unsigned long event_type, void *dev, void *user_data)
{
	(void)dev;
	(void)user_data;

	if (event_type == USB_BT_NOTIFY_DISCONNECT) {
		g_btUsbHbtPresent = false;
		g_btUsbHbtInitPendingAfterHostap = false;
		if (g_btHbtUsbHalReady)
			g_btUsbHbtReconnectAttachDelayPending = true;
		if (!g_btHbtUsbHalReady)
			return 0;
		g_btUsbHbtDetachPending = true;
		BTPostAsyncUsbBtDisconnectDetach();
		return 0;
	}
	if (event_type == USB_BT_NOTIFY_CONNECT) {
		g_btUsbHbtPresent = true;
		if (g_btUsbHbtDetachPending) {
			g_btUsbHbtReconnectAfterDetach = true;
			hsvc_log(HSVC_LL_NOTICE,
				"USB BT hotplug: CONNECT arrived while old DISCONNECT detach is pending; restart after detach\n");
			return 0;
		}
		if (g_btHbtUsbHalReady)
			return 0;
		BTPostAsyncUsbBtStartForPresentDevice("CONNECT");
		return 0;
	}
	return 0;
}

static void BTUsbHotplugRegisterOnce(void)
{
	int r;

	if (g_btUsbHotplugRegDisconnectOk && g_btUsbHotplugRegConnectOk) {
		g_btUsbHotplugRegistered = true;
		return;
	}

	if (!g_btUsbHotplugRegDisconnectOk) {
		r = hudi_sysnotify_event_register(USB_BT_NOTIFY_DISCONNECT, BtUsbHotplugSysnotifyCb, NULL);
		if (r == 0) {
			g_btUsbHotplugRegDisconnectOk = true;
			hsvc_log(HSVC_LL_NOTICE, "USB BT hotplug: DISCONNECT registered\n");
		} else {
			hsvc_log(HSVC_LL_WARNING, "USB BT hotplug: DISCONNECT register failed (%d)\n", r);
		}
	}
	if (!g_btUsbHotplugRegConnectOk) {
		r = hudi_sysnotify_event_register(USB_BT_NOTIFY_CONNECT, BtUsbHotplugSysnotifyCb, NULL);
		if (r == 0) {
			g_btUsbHotplugRegConnectOk = true;
			hsvc_log(HSVC_LL_NOTICE, "USB BT hotplug: CONNECT registered\n");
		} else {
			hsvc_log(HSVC_LL_WARNING, "USB BT hotplug: CONNECT register failed (%d)\n", r);
		}
	}
	if (g_btUsbHotplugRegDisconnectOk && g_btUsbHotplugRegConnectOk) {
		g_btUsbHotplugRegistered = true;
		hsvc_log(HSVC_LL_NOTICE, "USB BT hotplug: CONNECT and DISCONNECT both registered\n");
	}
}

static void BTGetNetMgrInfoCallback(const Request *request, const Response *response)
{
	(void)request;

	if (!response || !response->data)
		return;

	HsvcNetMgrNetInfo *netInfo = (HsvcNetMgrNetInfo *)response->data;
	if (netInfo->state == HSVC_NETMGR_STATE_AP_MODE
		|| netInfo->state == HSVC_NETMGR_STATE_P2PAP_MODE
		|| netInfo->state == HSVC_NETMGR_STATE_P2PAIRP2P_MODE
		|| netInfo->state == HSVC_NETMGR_STATE_AIRP2P_MODE)
		g_btNetMgrHostapReady = true;
}

static bool BTNetMgrNotifyMeansNetworkReady(int notifyType)
{
	return notifyType == HSVC_NETMGR_NOTIFY_HOSTAP_ENABLE
		|| notifyType == HSVC_NETMGR_NOTIFY_WPAS_STARTED
		|| notifyType == HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED;
}

static void *BTUsbHbtDeferredAttachThread(void *arg)
{
	uint32_t gen = (uint32_t)(uintptr_t)arg;
	unsigned int delay_ms = (unsigned int)HSVC_BT_HBT_USB_DEFERRED_ATTACH_DELAY_MS;

	if (delay_ms > 0)
		usleep((useconds_t)delay_ms * 1000U);

	if (gen != g_btUsbHbtDeferredAttachGen)
		return NULL;

	if (g_btUsbHbtInitPendingAfterHostap && g_btUsbHbtPresent && !g_btUsbHbtDetachPending) {
		g_btUsbHbtInitPendingAfterHostap = false;
		hsvc_log(HSVC_LL_NOTICE,
			"USB BT pending attach: flush after %ums delay (gen=%u)\n",
			delay_ms, (unsigned)gen);
		BTPostAsyncUsbBtStartForPresentDevice("deferred CONNECT");
	}
	return NULL;
}

static void BTScheduleFlushPendingUsbAttach(int notifyType)
{
	pthread_t tid;
	pthread_attr_t attr;
	uint32_t gen;

	if (!g_btUsbHbtInitPendingAfterHostap || !g_btUsbHbtPresent || g_btUsbHbtDetachPending)
		return;

	g_btNetMgrHostapReady = true;
	gen = ++g_btUsbHbtDeferredAttachGen;
	hsvc_log(HSVC_LL_NOTICE,
		"USB BT pending attach: network ready (notify=%d), schedule flush in %ums (gen=%u)\n",
		notifyType, (unsigned)HSVC_BT_HBT_USB_DEFERRED_ATTACH_DELAY_MS, (unsigned)gen);

	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, BTUsbHbtDeferredAttachThread,
		(void *)(uintptr_t)gen) != 0) {
		g_btUsbHbtDeferredAttachGen++;
		hsvc_log(HSVC_LL_WARNING,
			"USB BT pending attach: thread create failed, flush immediately\n");
		g_btUsbHbtInitPendingAfterHostap = false;
		BTPostAsyncUsbBtStartForPresentDevice("deferred CONNECT");
	}
	pthread_attr_destroy(&attr);
}

static bool BTIsHostapReady(void)
{
	Identity netMgrId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	Request request = {0};

	if (netMgrId.serviceId == INVALID_INDEX)
		return false;

	g_btNetMgrHostapReady = false;
	request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
	SAMGR_SendRequestSync((const Identity *)&netMgrId, &request, BTGetNetMgrInfoCallback);

	return g_btNetMgrHostapReady;
}

static void BTNetMgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = NULL;
	(void)consumer;
	(void)topic;

	if (!request || !request->data)
		return;

	notify = (HsvcNetMgrNotifyTopic *)request->data;
	hsvc_log(HSVC_LL_NOTICE, "bt init wait: netmgr notify type=%d\n", notify->notifyType);

	/* sysnotify may return -95 (e.g. EOPNOTSUPP / not ready) at cold boot; retry on netmgr traffic. */
	if (!g_btUsbHotplugRegistered)
		BTUsbHotplugRegisterOnce();

	if (!BTNetMgrNotifyMeansNetworkReady(notify->notifyType))
		return;

	hsvc_log(HSVC_LL_NOTICE,
		"network ready (notify=%d): USB BT attach only on pending CONNECT (delay=%ums)\n",
		notify->notifyType, (unsigned)HSVC_BT_HBT_USB_DEFERRED_ATTACH_DELAY_MS);
	BTScheduleFlushPendingUsbAttach(notify->notifyType);
}

static void BTSubscribeNetMgrTopic(void)
{
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	g_btNetMgrConsumer.Notify = BTNetMgrNotifyCallback;
	SAMGR_SubscribeTopic(&topic, &g_btNetMgrConsumer);
	hsvc_log(HSVC_LL_NOTICE, "bt init wait: subscribed netmgr notify topic\n");
}
#endif

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

#if defined(CONFIG_HSVC_BT_HBT_USB)
	BTUsbHotplugRegisterOnce();
	BTSubscribeNetMgrTopic();
	(void)BTIsHostapReady();
	hsvc_log(HSVC_LL_NOTICE,
		"HBT_USB: init deferred until USB_BT_NOTIFY_CONNECT (hostap_ready=%d); hotplug_registered=%d "
		"(disc=%d conn=%d)\n",
		g_btNetMgrHostapReady ? 1 : 0, g_btUsbHotplugRegistered ? 1 : 0,
		g_btUsbHotplugRegDisconnectOk ? 1 : 0, g_btUsbHotplugRegConnectOk ? 1 : 0);
	return TRUE;
#endif

	return BTServiceInitializeCore(service, identity);
}

static int Fake__BtDial(const HsvcBtDialReq* req)
{
    size_t number_len = strlen(req->number); 
    int ret = hudi_bluetooth_dial_back(g_btMgr.handle, number_len, req->number);
    if (ret != 0) {
        hsvc_log(HSVC_LL_ERROR, "%s: failed to dial number [%s], ret=%d\n", __func__, req->number, ret);
    } else {
        hsvc_log(HSVC_LL_NOTICE, "%s: dial number [%s] success\n", __func__, req->number);
    }
    return ret;
}

static int Fake__BtAnswerCall(void)
{
    int ret = hudi_bluetooth_call_answer(g_btMgr.handle);
    return ret;
}

static int Fake__BtHangUp(void)
{
    int ret = hudi_bluetooth_call_reject(g_btMgr.handle);
    return ret;
}

static int Fake__BtGetCallStatus(void)
{
    hudi_bluetooth_call_status_e callStatus;
    int ret = -1;

    ret = hudi_bluetooth_call_status_get(g_btMgr.handle, &callStatus);
    if (ret != 0) {
        hsvc_log(HSVC_LL_ERROR, "%s: get bt call status failed, ret=%d\n", __func__, ret);
        return ret;
    }

    hsvc_log(HSVC_LL_NOTICE, "%s: current bt call status: %d\n", __func__, (int)callStatus);
    return (int)callStatus;
}

static inline int map_music_play_ctrl(HsvcBtMusicPlayCtrl ctrl){

    const int ctrl_map[] = {
        [HSVC_BT_MUSIC_PLAY_PREV]    	= HUDI_BLUETOOTH_MUSIC_CTRL_PLAY_PREV,
        [HSVC_BT_MUSIC_PLAY_NEXT]    	= HUDI_BLUETOOTH_MUSIC_CTRL_PLAY_NEXT,
        [HSVC_BT_MUSIC_CTRL_PLAY]    	= HUDI_BLUETOOTH_MUSIC_CTRL_PLAY,
        [HSVC_BT_MUSIC_CTRL_PAUSE]   	= HUDI_BLUETOOTH_MUSIC_CTRL_PAUSE,
        [HSVC_BT_MUSIC_CTRL_VOLUME_UP]	= HUDI_BLUETOOTH_MUSIC_CTRL_VOL_UP,
        [HSVC_BT_MUSIC_CTRL_VOLUME_DOWN]= HUDI_BLUETOOTH_MUSIC_CTRL_VOL_DOWN,
    };

    if (ctrl < 0 || ctrl >= (int)(sizeof(ctrl_map) / sizeof(ctrl_map[0]))) {
        return -1;
    }

    return ctrl_map[ctrl];
}

static int Fake__BtMusicPlayCtrl(Request* msg)
{
	UNTESTED();
	int ret = -1;
	HsvcBtMusicPlayCtrl ctrl = (HsvcBtMusicPlayCtrl)(intptr_t)msg->data;

	int value = map_music_play_ctrl(ctrl);
	if(value < 0){
		return -1;
	}

	if(ret == -1){
	hudi_bluetooth_report_music_track_detials_enabled_set(g_btMgr.handle, true);
	}

	ret = hudi_bluetooth_music_play_ctrl(g_btMgr.handle, value);

	fprintf(stderr, "[INFO] (%s: %d) %s: play ctrl: %d\n", __FILE__, __LINE__, __func__, value);	
	
	return 0;
}

static int Fake__BtGetMusicInfo(msg)
{
	char name_buf[256] = {0};
	char singer_buf[256] = {0};
	char album_buf[256] = {0};
	size_t name_len;
	size_t singer_len;
	size_t album_len;
	size_t total_len;
	size_t total_size;
	size_t name_offset;
	size_t singer_offset;
	size_t album_offset;
	HsvcBtMusicInfoResp *resp;

	pthread_mutex_lock(&g_btMgr.mutex);
	if (musicName)
		strncpy(name_buf, musicName, sizeof(name_buf) - 1);
	if (musicAlbum)
		strncpy(singer_buf, musicAlbum, sizeof(singer_buf) - 1);
	if (musicLyric)
		strncpy(album_buf, musicLyric, sizeof(album_buf) - 1);
	pthread_mutex_unlock(&g_btMgr.mutex);

	name_len = strlen(name_buf);
	singer_len = strlen(singer_buf);
	album_len = strlen(album_buf);
	total_len = (name_len + 1) + (singer_len + 1) + (album_len + 1);

	total_size = sizeof(HsvcBtMusicInfoResp) + total_len;
	resp = (HsvcBtMusicInfoResp *)malloc(total_size);
	if (resp == NULL)
		return -1;
	memset(resp, 0, total_size);

	name_offset = 0;
	singer_offset = name_offset + name_len + 1;
	album_offset = singer_offset + singer_len + 1;

	resp->len = total_len;
	resp->nameOffset = name_offset;
	resp->singerOffset = singer_offset;
	resp->albumOffset = album_offset;
	memcpy(resp->buf + name_offset, name_buf, name_len + 1);
	memcpy(resp->buf + singer_offset, singer_buf, singer_len + 1);
	memcpy(resp->buf + album_offset, album_buf, album_len + 1);

	Response response = { .data = (void *)resp, .len = total_size };
	SAMGR_SendResponse(msg, &response);
	return 0;
}

static void convert_bt_date_format(const char* src_date, char* dst_date, size_t dst_date_len, char* dst_time, size_t dst_time_len)
{
    if (src_date == NULL || dst_date == NULL || dst_time == NULL) {
        return;
    }
    if (dst_date_len < 11 || dst_time_len < 9) { 
        return;
    }

    size_t src_len = strlen(src_date);
    if (src_len < 15 || src_date[8] != 'T') {
        strncpy(dst_date, src_date, dst_date_len - 1);
        dst_date[dst_date_len - 1] = '\0';
        strncpy(dst_time, "invalid", dst_time_len - 1);
        dst_time[dst_time_len - 1] = '\0';
        return;
    }

    snprintf(dst_date, dst_date_len, "%c%c%c%c/%c%c/%c%c",
             src_date[0], src_date[1], src_date[2], src_date[3],
             src_date[4], src_date[5],
             src_date[6], src_date[7]);

    snprintf(dst_time, dst_time_len, "%c%c:%c%c:%c%c",
             src_date[9], src_date[10],
             src_date[11], src_date[12],
             src_date[13], src_date[14]);
}

static int Fake__BtGetCallLog(Request* msg)
{
    UNTESTED();
    int ret = -1;
    HsvcBtGetCallLogResp* resp = NULL;
    hudi_bluetooth_pbap_list_t pbap_list = {0};
    const size_t max_call_log_count = 100;
    size_t total_size = sizeof(HsvcBtGetCallLogResp) + max_call_log_count * sizeof(HsvcBtCallLogItem);
    resp = (HsvcBtGetCallLogResp*)malloc(total_size);
    if (resp == NULL) {
        hsvc_log(HSVC_LL_ERROR,"%s: malloc HsvcBtGetCallLogResp failed\n", __func__);
        return -1;
    }
    memset(resp, 0, total_size);
    resp->count = 0; 

    hudi_bluetooth_pbap_list_init(&pbap_list, 0);

    ret = hudi_bluetooth_pbap_part_get(g_btMgr.handle, &pbap_list);
    if (ret != 0) {
        hsvc_log(HSVC_LL_ERROR,"%s: hudi_bluetooth_pbap_part_get failed, ret=%d\n", __func__, ret);
        free(resp);
        resp = NULL;
        hudi_bluetooth_pbap_list_uninit(&pbap_list);
        return ret;
    }

    hsvc_log(HSVC_LL_DEBUG,"%s: hudi_bluetooth_pbap_part_get success, pbap list count=%zu, capacity=%zu\n",
           __func__, pbap_list.count, pbap_list.capacity);

    if (pbap_list.items == NULL) {
        hsvc_log(HSVC_LL_ERROR,"%s: pbap_list.items is NULL, no data to process\n", __func__);
    } else {
        size_t process_count = (pbap_list.count > max_call_log_count) ? max_call_log_count : pbap_list.count;
        resp->count = process_count; 

        for (size_t i = 0; i < process_count; ++i) {
            hudi_bluetooth_pbap_item_t* pbap_item = pbap_list.items[i];
            if (pbap_item == NULL) {
                continue;
            }

            const char* item_name = &pbap_item->str[pbap_item->name_offset];
            const char* item_number = &pbap_item->str[pbap_item->number_offset];
            const char* item_date = &pbap_item->str[pbap_item->date_offset];

            char conv_date[32] = {0};
            char conv_time[32] = {0};
   
            convert_bt_date_format(item_date, conv_date, sizeof(conv_date), conv_time, sizeof(conv_time));

            resp->items[i].type = pbap_item->type;

            strncpy(resp->items[i].name, item_name, sizeof(resp->items[i].name) - 1);
            resp->items[i].name[sizeof(resp->items[i].name) - 1] = '\0';

            strncpy(resp->items[i].number, item_number, sizeof(resp->items[i].number) - 1);
            resp->items[i].number[sizeof(resp->items[i].number) - 1] = '\0';

            strncpy(resp->items[i].data, item_date, sizeof(resp->items[i].data) - 1);
            resp->items[i].data[sizeof(resp->items[i].data) - 1] = '\0';

            strncpy(resp->items[i].date_str, conv_date, sizeof(resp->items[i].date_str) - 1);
            resp->items[i].date_str[sizeof(resp->items[i].date_str) - 1] = '\0';

            strncpy(resp->items[i].time_str, conv_time, sizeof(resp->items[i].time_str) - 1);
            resp->items[i].time_str[sizeof(resp->items[i].time_str) - 1] = '\0';
        }
    }
    Response response = { .data = (void*)resp, .len = total_size };
    SAMGR_SendResponse(msg, &response);

    hudi_bluetooth_pbap_list_uninit(&pbap_list);

    ret = 0;
    return ret;
}

static int Fake__BtSyncContacts(Request* msg)
{
    UNTESTED();
    int ret = -1;
    HsvcBtSyncContactsResp* resp = NULL; 
    hudi_bluetooth_pbap_list_t pbap_list = {0};

    const size_t max_contacts_count = 200;  
    size_t total_size = sizeof(HsvcBtSyncContactsResp) + 
                       (max_contacts_count - 1) * sizeof(HsvcBtContactsItem);  
    resp = (HsvcBtSyncContactsResp*)malloc(total_size);
    if (resp == NULL) {
        hsvc_log(HSVC_LL_ERROR,"%s: malloc HsvcBtSyncContactsResp failed\n", __func__);
        return -1;
    }
    memset(resp, 0, total_size); 
    resp->count = 0;

    hudi_bluetooth_pbap_list_init(&pbap_list, 0);

    ret = hudi_bluetooth_pbap_name_get(g_btMgr.handle, &pbap_list);
    if (ret != 0) {
        hsvc_log(HSVC_LL_ERROR,"%s: hudi_bluetooth_pbap_name_get failed, ret=%d\n", __func__, ret);
        free(resp);
        resp = NULL;
        hudi_bluetooth_pbap_list_uninit(&pbap_list);
        return ret;
    }

    if (pbap_list.items == NULL) {
        hsvc_log(HSVC_LL_DEBUG,"%s: pbap_list.items is NULL, no data to process\n", __func__);
    } else {
		size_t contact_index = 0;  
        size_t process_count = (pbap_list.count > max_contacts_count) ? 
                               max_contacts_count : pbap_list.count;


		resp->count = process_count; 

        for (size_t i = 0; i < process_count; ++i) {
            hudi_bluetooth_pbap_item_t* pbap_item = pbap_list.items[i];
            if (pbap_item == NULL) {
                continue;
            }

            const char* item_name = &pbap_item->str[pbap_item->name_offset];
            const char* item_number = &pbap_item->str[pbap_item->number_offset];

            strncpy(resp->items[i].name, item_name, 
                   sizeof(resp->items[i].name) - 1);
            resp->items[i].name[sizeof(resp->items[i].name) - 1] = '\0';

            strncpy(resp->items[i].number, item_number, 
                   sizeof(resp->items[i].number) - 1);
            resp->items[i].number[sizeof(resp->items[i].number) - 1] = '\0';

          
        }
    }
    Response response = { .data = (void*)resp, .len = total_size };
    SAMGR_SendResponse(msg, &response);
    hudi_bluetooth_pbap_list_uninit(&pbap_list);
    ret = 0;
    return ret;
}

static int Fake__BtGetDeviceInfo(Request* msg)
{
	TODO();
	static const char name[32] = {0};
	static const char number[] = "11122223333";

	memset(name, 0, sizeof(name));
	(void)hudi_bluetooth_host_name_get(g_btMgr.handle, name);
	size_t len = strlen(name) + 1;
	size_t total_size = sizeof(HsvcBtGetDeviceInfoResp) + len + 1;
	HsvcBtGetDeviceInfoResp* resp = (HsvcBtGetDeviceInfoResp*)malloc(total_size);	
	if (resp == NULL)
		return -1;

	memset(resp, 0, total_size);

	resp->len = len;
	strncpy(resp->number, number, sizeof(resp->number));
	strncpy(resp->name, name, len);
	Response response = { .data = (void*)resp, .len = total_size };
	SAMGR_SendResponse(msg, &response);
	return 0;
}

static int BtGetDeviceInfo(Request* msg)
{
	char name[32] = { 0 };
	char number[HSVC_BT_PHONE_NUMBER_COUNT] = { 0 };
	size_t name_len;
	size_t total_size;
	HsvcBtGetDeviceInfoResp *resp;

	if (!g_btMgr.handle)
		return -1;

	(void)hudi_bluetooth_host_name_get(g_btMgr.handle, name);
	name_len = strlen(name) + 1;
	total_size = sizeof(HsvcBtGetDeviceInfoResp) + name_len + 1;
	resp = (HsvcBtGetDeviceInfoResp *)malloc(total_size);
	if (resp == NULL)
		return -1;

	memset(resp, 0, total_size);
	resp->len = name_len;
	strncpy(resp->number, number, sizeof(resp->number) - 1);
	if (name_len > 1)
		memcpy(resp->name, name, name_len);

	Response response = { .data = (void *)resp, .len = total_size };
	SAMGR_SendResponse(msg, &response);
	return 0;
}
static int BtGetDateTime(Request* msg)
{
	hudi_bluetooth_date_time_t date_time = {0};
	HsvcBtGetDateTimeResp* resp = (HsvcBtGetDateTimeResp*)malloc(sizeof(HsvcBtGetDateTimeResp));
	hudi_bluetooth_host_date_time_get(g_btMgr.handle, &date_time);

	resp->year = date_time.year;
	resp->month = date_time.month;
	resp->day = date_time.day;
	resp->hour = date_time.hour;
	resp->minute = date_time.minute;
	resp->second = date_time.second;

	Response response = { .data = (void*)resp, .len = sizeof(HsvcBtGetDateTimeResp) };
	SAMGR_SendResponse(msg, &response);
	return 0;	

}

static int BtSetSocDateTime(Request* msg)
{
	HsvcBtGetDateTimeResp *req;
	hudi_bluetooth_date_time_t date_time = { 0 };
	if (msg == NULL || msg->data == NULL || msg->len < sizeof(HsvcBtGetDateTimeResp))
		return -EINVAL;
	req = (HsvcBtGetDateTimeResp *)msg->data;
	date_time.year = req->year;
	date_time.month = req->month;
	date_time.day = req->day;
	date_time.hour = req->hour;
	date_time.minute = req->minute;
	date_time.second = req->second;
	return hudi_bluetooth_soc_date_time_set(g_btMgr.handle, &date_time);
}
static int BtGetSocDateTime(Request* msg)
{
	int ret;
	hudi_bluetooth_date_time_t date_time = { 0 };
	HsvcBtGetDateTimeResp *resp;
	Response response = { 0 };
	ret = hudi_bluetooth_soc_date_time_get(g_btMgr.handle, &date_time);
	if (ret != 0)
		return ret;
	resp = malloc(sizeof(*resp));
	if (resp == NULL)
		return -ENOMEM;
	resp->year = date_time.year;
	resp->month = date_time.month;
	resp->day = date_time.day;
	resp->hour = date_time.hour;
	resp->minute = date_time.minute;
	resp->second = date_time.second;
	response.data = resp;
	response.len = sizeof(*resp);
	SAMGR_SendResponse(msg, &response);
	return 0;
}
static HsvcBtVoiceToPhone g_voiceToPhone = HSVC_BT_VOICE_TO_PHONE_OFF;
static int Fake__BtGetVoiceToPhone(Request* msg)
{
	UNTESTED();
	HsvcBtVoiceToPhone ctrl = g_voiceToPhone;
	const char* str = "UNKNOWN";
	switch (ctrl) {
	case HSVC_BT_VOICE_TO_PHONE_OFF:
		str = "OFF";
			break;
	case HSVC_BT_VOICE_TO_PHONE_ON:
		str = "ON";
		break;
	default:
		return -1;
	}

	fprintf(stderr, "[INFO] (%s: %d) %s: get voice to phone: %s\n", __FILE__, __LINE__, __func__, str);

	return ctrl;
}

static int Fake__BtSetVoiceToPhone(Request* msg)
{
	UNTESTED();
	HsvcBtVoiceToPhone ctrl = (HsvcBtVoiceToPhone)(intptr_t)msg->data;
	const char* str = "UNKNOWN";
	switch (ctrl) {
	case HSVC_BT_VOICE_TO_PHONE_OFF:
		str = "OFF";
		break;
	case HSVC_BT_VOICE_TO_PHONE_ON:
		str = "ON";
		break;
	default:
		return -1;
	}

	fprintf(stderr, "[INFO] (%s: %d) %s: set voice to phone: %s\n", __FILE__, __LINE__, __func__, str);
	g_voiceToPhone = ctrl;

	return (int)ctrl;
}

static int Fake__BtGetMusicLyric(Request* msg)
{
	UNTESTED();
	static idx = 0;

	static const size_t count = 4;
	static const char* lyrics[] = {
		"I see trees of green, red roses too",
		"I see them bloom for me and you",
		"And I think to myself, what a wonderful world",
		"I see skies of blue and clouds of white",
	};

	const char* lyric = lyrics[idx];
	idx = (idx + 1) % count;

	size_t lyric_len = strlen(lyric);
	size_t total_size = sizeof(HsvcBtMusicLyricResp) + lyric_len + 1;

	HsvcBtMusicLyricResp* resp = (HsvcBtMusicLyricResp*)malloc(total_size);

	if (resp == NULL)
		return -1;

	memset(resp, 0, total_size);

	resp->len = lyric_len + 1;

	strncpy(resp->lyric, lyric, resp->len);

	Response response = { .data = (void*)resp, .len = total_size };

	SAMGR_SendResponse(msg, &response);

	return 0;
}

static inline int map_app_mode_set(HsvcBtAppTaskMode ctrl)
{
	const int ctrl_map[] = {
		[HSVC_APP_TASK_DUMMY]    = HUDI_BLUETOOTH_APP_TASK_DUMMY,
		[HSVC_APP_TASK_IIS]    = HUDI_BLUETOOTH_APP_TASK_IIS,
		[HSVC_APP_TASK_BT]    = HUDI_BLUETOOTH_APP_TASK_BT,
		[HSVC_APP_TASK_FMRX]   = HUDI_BLUETOOTH_APP_TASK_FMRX,
		[HSVC_APP_TASK_SPDIF]   = HUDI_BLUETOOTH_APP_TASK_SPDIF,
		[HSVC_APP_TASK_AV_IN]   = HUDI_BLUETOOTH_APP_TASK_AV_IN,
	};

	if (ctrl < 0 || ctrl >= (int)(sizeof(ctrl_map) / sizeof(ctrl_map[0]))) {
		return -1;
	}

	return ctrl_map[ctrl];
}

static int Fake__BtSetAppTaskMode(Request* msg)
{
	UNTESTED();
	int ret = -1;
	HsvcBtAppTaskMode ctrl = (HsvcBtAppTaskMode)(intptr_t)msg->data;

	int mode = map_app_mode_set(ctrl);
	if(mode < 0){
		return -1;
	}

	ret = hudi_bluetooth_app_task_set(g_btMgr.handle, mode);
	hsvc_log(HSVC_LL_NOTICE,"BT app task mode: %d", mode);

	if (ret != 0)
		return -1;

	fprintf(stderr, "[INFO] (%s: %d) %s: mode ctrl: %d\n", __FILE__, __LINE__, __func__, mode);

	return 0;
}

//Mute Amplifier via I2SO GPIO
static void SndGpioMuteSet(bool mute)
{
	unsigned int pinNum;
	unsigned int polor;

	if (BTGetI2SOMuteParam(&pinNum, &polor) != 0) {
		return;
	}

	hudi_gpio_configure(pinNum, HUDI_GPIO_DIR_OUTPUT);
	if (mute) {
		hudi_gpio_output_set(pinNum, !polor);
	} else {
		hudi_gpio_output_set(pinNum, polor);
	}
}

static int BtMapRfcomConnectMode(HsvcBtRfcomConnectMode mode, hudi_bluetooth_rfcom_connect_mode_e *hudi_mode)
{
	switch (mode) {
	case HSVC_BT_RFCOM_CONNECT_MODE_BLUETOOTH:
		*hudi_mode = HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_BLUETOOTH;
		break;
	case HSVC_BT_RFCOM_CONNECT_MODE_CARPLAY:
		*hudi_mode = HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARPLAY;
		break;
	case HSVC_BT_RFCOM_CONNECT_MODE_ANDROID_AUTO:
		*hudi_mode = HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_ANDROID_AUTO;
		break;
	case HSVC_BT_RFCOM_CONNECT_MODE_CARLIFE:
		*hudi_mode = HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_CARLIFE;
		break;
	case HSVC_BT_RFCOM_CONNECT_MODE_HICAR:
		*hudi_mode = HUDI_BLUETOOTH_RFCOM_CONNECT_MODE_HICAR;
		break;
	default:
		return -1;
	}

	return 0;
}
#define BT_OTA_DCF_SUFFIX ".upd"
#define BT_OTA_AUTO_SEARCH_DIR "/media"

static int BTReadFirmwareFile(const char *path, uint8_t **out_data, uint32_t *out_len)
{
	struct stat st;
	int fd = -1;
	uint8_t *data = NULL;
	ssize_t rd;
	uint32_t total = 0;

	if (!path || path[0] == '\0' || !out_data || !out_len)
		return -EINVAL;

	if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
		return -ENOENT;

	if (st.st_size <= 0 || (uint64_t)st.st_size > UINT32_MAX)
		return -EFBIG;

	fd = open(path, O_RDONLY);
	if (fd < 0)
		return -errno;

	data = (uint8_t *)malloc(st.st_size);
	if (!data) {
		close(fd);
		return -ENOMEM;
	}

	while (total < (uint32_t)st.st_size) {
		rd = read(fd, data + total, (uint32_t)st.st_size - total);
		if (rd < 0) {
			if (errno == EINTR)
				continue;
			free(data);
			close(fd);
			return -errno;
		}
		if (rd == 0)
			break;
		total += (uint32_t)rd;
	}
	close(fd);

	if (total != (uint32_t)st.st_size) {
		free(data);
		return -EIO;
	}

	*out_data = data;
	*out_len = total;
	return 0;
}

static int BTSearchDcfRecursive(const char *dir, char *out_path, size_t out_size)
{
	DIR *dp;
	struct dirent *entry;
	struct stat st;
	char sub_path[512];
	int found = -ENOENT;
	size_t name_len, suffix_len;

	dp = opendir(dir);
	if (!dp)
		return -errno;

	suffix_len = strlen(BT_OTA_DCF_SUFFIX);
	while ((entry = readdir(dp)) != NULL) {
		if (entry->d_name[0] == '.')
			continue;

		name_len = strlen(entry->d_name);
		if (snprintf(sub_path, sizeof(sub_path), "%s/%s", dir, entry->d_name) >= (int)sizeof(sub_path))
			continue;

		if (stat(sub_path, &st) != 0)
			continue;

		if (S_ISDIR(st.st_mode)) {
			found = BTSearchDcfRecursive(sub_path, out_path, out_size);
			if (found == 0)
				break;
		} else if (S_ISREG(st.st_mode) && name_len > suffix_len &&
			   strcmp(entry->d_name + name_len - suffix_len, BT_OTA_DCF_SUFFIX) == 0) {
			if (snprintf(out_path, out_size, "%s", sub_path) < (int)out_size) {
				found = 0;
				break;
			}
		}
	}
	closedir(dp);
	return found;
}

static int BTAutoSearchDcf(char *out_path, size_t out_size)
{
	return BTSearchDcfRecursive(BT_OTA_AUTO_SEARCH_DIR, out_path, out_size);
}

#ifndef HSVC_BT_OTA_PROGRESS_INTERVAL_MS
#define HSVC_BT_OTA_PROGRESS_INTERVAL_MS 200
#endif

#ifndef HSVC_BT_OTA_TIMEOUT_MS
#define HSVC_BT_OTA_TIMEOUT_MS 600000
#endif

static int BTOtaFindFirmware(const char *input_path, char *out_path, size_t out_size)
{
	struct stat st;
	char auto_path[512] = { 0 };

	if (!out_path || out_size == 0)
		return -EINVAL;

	if (input_path && input_path[0] != '\0') {
		if (stat(input_path, &st) == 0 && S_ISREG(st.st_mode)) {
			if (snprintf(out_path, out_size, "%s", input_path) < (int)out_size)
				return 0;
			return -ENAMETOOLONG;
		}
	}

	if (BTAutoSearchDcf(auto_path, sizeof(auto_path)) == 0) {
		if (stat(auto_path, &st) == 0 && S_ISREG(st.st_mode)) {
			if (snprintf(out_path, out_size, "%s", auto_path) < (int)out_size)
				return 0;
			return -ENAMETOOLONG;
		}
	}

	return -ENOENT;
}

typedef struct {
	uint8_t *data;
	uint32_t len;
} BTOtaUpgradeCtx;

static BTOtaUpgradeCtx *g_btOtaCtx = NULL;

static void BTPublishOtaProgress(uint8_t progress)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = {0};

	notify.notifyType = HSVC_BT_NOTIFY_OTA_PROGRESS_UPDATE;
	notify.otaProgress.progress = progress;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	hsvc_log(HSVC_LL_NOTICE, "[BT] ota progress: %u%%\n", (unsigned)progress);
}

static void BTPublishOtaSuccess(void)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = {0};

	notify.notifyType = HSVC_BT_NOTIFY_OTA_RESULT_SUCCESS;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	hsvc_log(HSVC_LL_NOTICE, "[BT] ota result: success\n");
}

static void BTPublishOtaFailed(void)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = {0};

	notify.notifyType = HSVC_BT_NOTIFY_OTA_RESULT_FAILED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	hsvc_log(HSVC_LL_WARNING, "[BT] ota result: failed\n");
}

static uint8_t BTOtaProgressCalc(uint32_t sent, uint32_t total)
{
	if (total == 0)
		return 0;
	if (sent >= total)
		return 100;
	return (uint8_t)((sent * 100ULL) / total);
}

static void *BTOtaProgressThread(void *arg)
{
	BTOtaUpgradeCtx *ctx = (BTOtaUpgradeCtx *)arg;
	bool queried_in_progress = false;
	uint32_t sent = 0;
	uint32_t total = 0;
	uint8_t progress = 0;
	uint32_t elapsed_ms = 0;
	if (!ctx)
		return NULL;

	/* 等待 OTA 真正开始（in_progress = true） */
	while (!queried_in_progress && elapsed_ms < HSVC_BT_OTA_TIMEOUT_MS) {
		int prog_ret = hudi_bluetooth_ota_progress(g_btMgr.handle, &sent, &total, &queried_in_progress);

		if (prog_ret == 0 && queried_in_progress) {
			printf("[BT] OTA started, total=%u\n", (unsigned)total);
			break;
		}
		usleep(50 * 1000);  // 50ms 轮询
		elapsed_ms += 50;
	}

	if (!queried_in_progress) {
		hsvc_log(HSVC_LL_WARNING, "[BT] OTA start timeout\n");
		BTPublishOtaFailed();
		return NULL;
	}

	/* 开始监控进度 */
	elapsed_ms = 0;
	while (1) {
		int prog_ret = hudi_bluetooth_ota_progress(g_btMgr.handle, &sent, &total, &queried_in_progress);
		if (prog_ret != 0) {
			hsvc_log(HSVC_LL_WARNING, "[BT] ota progress query failed: %d\n", prog_ret);
		}

		progress = BTOtaProgressCalc(sent, total);
		BTPublishOtaProgress(progress);
		hsvc_log(HSVC_LL_NOTICE, "[BT] OTA progress: %u%% (sent=%u, total=%u)\n", (unsigned)progress, (unsigned)sent, (unsigned)total);
		if (progress >= 100) {
			BTPublishOtaSuccess();
			break;
		}

		if (elapsed_ms >= HSVC_BT_OTA_TIMEOUT_MS) {
			hsvc_log(HSVC_LL_WARNING, "[BT] ota upgrade timeout (%u ms)\n",
				 (unsigned)HSVC_BT_OTA_TIMEOUT_MS);
			(void)hudi_bluetooth_ota_abort(g_btMgr.handle);
			break;
		}

		usleep(HSVC_BT_OTA_PROGRESS_INTERVAL_MS * 1000);
		elapsed_ms += HSVC_BT_OTA_PROGRESS_INTERVAL_MS;
	}


	return NULL;
}

static void *BTOtaUpgradeThread(void *arg)
{
	BTOtaUpgradeCtx *ctx = (BTOtaUpgradeCtx *)arg;
	pthread_t progress_tid = 0;
	pthread_attr_t attr;
	int ret = -EINVAL;

	if (!ctx || !ctx->data || ctx->len == 0) {
		if (ctx) {
			free(ctx->data);
			free(ctx);
		}
		return NULL;
	}

	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_JOINABLE);
	if (pthread_create(&progress_tid, &attr, BTOtaProgressThread, ctx) != 0) {
		pthread_attr_destroy(&attr);
		hsvc_log(HSVC_LL_WARNING, "[BT] ota progress thread create failed\n");
		BTPublishOtaFailed();
		free(ctx->data);
		free(ctx);
		pthread_mutex_lock(&g_btMgr.mutex);
		g_btOtaCtx = NULL;
		pthread_mutex_unlock(&g_btMgr.mutex);
		return NULL;
	}

	ret = hudi_bluetooth_ota_upgrade(g_btMgr.handle, ctx->data, ctx->len);
	hsvc_log(HSVC_LL_NOTICE, "[BT] ota upgrade init, ret=%d\n", ret);

	if (ret != 0) {
		BTPublishOtaFailed();
		free(ctx->data);
		free(ctx);
		pthread_mutex_lock(&g_btMgr.mutex);
		g_btOtaCtx = NULL;
		pthread_mutex_unlock(&g_btMgr.mutex);
		return NULL;
	}

	// pthread_attr_init(&attr);
	// pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_JOINABLE);
	// if (pthread_create(&progress_tid, &attr, BTOtaProgressThread, ctx) != 0) {
	// 	pthread_attr_destroy(&attr);
	// 	hsvc_log(HSVC_LL_WARNING, "[BT] ota progress thread create failed\n");
	// 	BTPublishOtaFailed();
	// 	free(ctx->data);
	// 	free(ctx);
	// 	pthread_mutex_lock(&g_btMgr.mutex);
	// 	g_btOtaCtx = NULL;
	// 	pthread_mutex_unlock(&g_btMgr.mutex);
	// 	return NULL;
	// }
	pthread_attr_destroy(&attr);

	pthread_join(progress_tid, NULL);

	free(ctx->data);
	free(ctx);

	pthread_mutex_lock(&g_btMgr.mutex);
	g_btOtaCtx = NULL;
	pthread_mutex_unlock(&g_btMgr.mutex);
	return NULL;
}

static HsvcBtPhoneNumberResp *BtPhoneNumberRespCreate(const hudi_bluetooth_phone_number_t *hudi_number,
						      size_t *response_len)
{
	HsvcBtPhoneNumberResp *resp;
	size_t number_len;
	size_t total_size;

	if (hudi_number == NULL || response_len == NULL)
		return NULL;

	number_len = hudi_number->len;
	if (number_len >= HSVC_BT_PHONE_NUMBER_COUNT) {
		hsvc_log(HSVC_LL_WARNING,
			"%s: phone number is too long, truncate from %zu to %u\n",
			__func__, number_len,
			(unsigned int)(HSVC_BT_PHONE_NUMBER_COUNT - 1));
		number_len = HSVC_BT_PHONE_NUMBER_COUNT - 1;
	}
	number_len = strnlen(hudi_number->number, number_len);

	total_size = sizeof(*resp) + number_len;
	resp = (HsvcBtPhoneNumberResp *)malloc(total_size);
	if (resp == NULL)
		return NULL;

	memset(resp, 0, total_size);
	resp->len = number_len;
	memcpy(resp->number, hudi_number->number, number_len);
	resp->number[number_len] = '\0';
	*response_len = total_size; // sizeof(resp->len) + number_len + 1;
	return resp;
}
static BOOL MessageHandle(Service *service, Request *msg)
{
	int ret = 0;
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	if (!g_btMgr.handle
#if defined(CONFIG_HSVC_BT_HBT_USB)
		&& msg->msgId != HSVC_BT_MSG_INTERNAL_TRY_INIT_ASYNC
		&& msg->msgId != HSVC_BT_MSG_INTERNAL_USB_BT_DISCONNECT_DETACH
		&& msg->msgId != HSVC_BT_MSG_INTERNAL_USB_BT_CONNECT_ATTACH
#endif
	)
		return false;


	switch (msg->msgId) {
	case HSVC_BT_MSG_INTERNAL_SAVE_SOC_TIME_AND_ACK: {
		int time_ret = BTSaveSystemTimeToBluetooth();
		if (time_ret != 0)
			hsvc_log(HSVC_LL_WARNING, "SOC time: save before shutdown failed ret=%d\n", time_ret);
		ret = hudi_bluetooth_bt_shutdown_ack(g_btMgr.handle);
		hsvc_log(ret == 0 ? HSVC_LL_NOTICE : HSVC_LL_WARNING,
			"SOC time: shutdown ACK ret=%d\n", ret);
		break;
	}

#if defined(CONFIG_HSVC_BT_HBT_USB)
	case HSVC_BT_MSG_INTERNAL_TRY_INIT_ASYNC: {
		if (!BTServiceTryInitialize())
			hsvc_log(HSVC_LL_WARNING, "deferred bt init failed, wait next trigger\n");
		break;
	}
	case HSVC_BT_MSG_INTERNAL_USB_BT_DISCONNECT_DETACH: {
		if (!g_btMgr.handle || !g_btHbtUsbHalReady) {
			BTHidResetUsbRuntimeState("skipped detach");
			g_btUsbHbtDetachPending = false;
			if (g_btUsbHbtPresent || g_btUsbHbtReconnectAfterDetach) {
				g_btUsbHbtReconnectAfterDetach = false;
				BTPostAsyncUsbBtStartForPresentDevice("CONNECT after skipped detach");
			}
			break;
		}
		hsvc_log(HSVC_LL_NOTICE, "USB BT dongle removed -> hudi_bluetooth_power_off (HBT stack deattach)\n");
		BTHidResetUsbRuntimeState("power_off");
		ret = hudi_bluetooth_power_off(g_btMgr.handle);
		hsvc_log(HSVC_LL_NOTICE, "USB BT power_off done ret=%d\n", ret);
		g_btHbtUsbHalReady = false;
		g_btUsbHbtDetachPending = false;
		if (g_btUsbHbtPresent || g_btUsbHbtReconnectAfterDetach) {
			g_btUsbHbtReconnectAfterDetach = false;
			hsvc_log(HSVC_LL_NOTICE,
				"USB BT dongle reconnected during detach -> post async stack restore\n");
			BTPostAsyncUsbBtStartForPresentDevice("CONNECT after detach");
		}
		break;
	}
	case HSVC_BT_MSG_INTERNAL_USB_BT_CONNECT_ATTACH: {
		if (!g_btMgr.handle || g_btHbtUsbHalReady)
			break;
		if (g_btUsbHbtReconnectAttachDelayPending) {
			g_btUsbHbtReconnectAttachDelayPending = false;
			hsvc_log(HSVC_LL_NOTICE,
				"USB BT attach: post-reconnect delay %ums before stack restore\n",
				(unsigned)HSVC_BT_HBT_USB_RECONNECT_ATTACH_DELAY_MS);
			usleep((useconds_t)HSVC_BT_HBT_USB_RECONNECT_ATTACH_DELAY_MS * 1000U);
		}
		hsvc_log(HSVC_LL_NOTICE, "USB BT dongle present -> hudi_bluetooth_hbt_usb_attach (restore stack)\n");
		ret = hudi_bluetooth_hbt_usb_attach(g_btMgr.handle);
		if (ret == 0) {
			g_btHbtUsbHalReady = true;
			g_btUsbHbtReconnectAfterDetach = false;
			hsvc_log(HSVC_LL_NOTICE, "USB BT stack restore ok\n");
		} else {
			hsvc_log(HSVC_LL_WARNING, "USB BT stack restore failed ret=%d\n", ret);
		}
		break;
	}
#endif

	case HSVC_BT_MSG_OPEN_SESSION: {
		break;
	}

	case HSVC_BT_MSG_GET_INFO_NAME:{
		BTDeviceRename(g_btMgr.config.name);
		hudi_bluetooth_rf_on(g_btMgr.handle);

		hudi_bluetooth_mac_addr_get(g_btMgr.handle, g_btMgr.mac);
		hudi_bluetooth_firmware_ver_get(g_btMgr.handle, g_btMgr.version);
		
		Topic topic = TOPIC_HSVC_BT_NOTIFY;
		HsvcBtNotifyTopic notify = {0};
		notify.notifyType = HSVC_BT_NOTIFY_DEV_STATUS_ACTIVE;
		memcpy(notify.info.mac, g_btMgr.mac, sizeof(notify.info.mac));
		memcpy(notify.info.name, g_btMgr.config.name, sizeof(notify.info.name));
		memcpy(notify.info.version, g_btMgr.version, sizeof(notify.info.version));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HSVC_BT_MSG_SET_CONFIG: {
		pthread_mutex_lock(&g_btMgr.mutex);
		memcpy(&g_btMgr.config, msg->data, sizeof(g_btMgr.config));
		if (g_btMgr.isReady) {
			BTDeviceRename(g_btMgr.config.name);
			hudi_bluetooth_rf_on(g_btMgr.handle);
			Topic topic = TOPIC_HSVC_BT_NOTIFY;
			HsvcBtNotifyTopic notify = {0};
			notify.notifyType = HSVC_BT_NOTIFY_DEV_STATUS_ACTIVE;
			memcpy(notify.info.mac, g_btMgr.mac, sizeof(notify.info.mac));
			memcpy(notify.info.name, g_btMgr.config.name, sizeof(notify.info.name));
			memcpy(notify.info.version, g_btMgr.version, sizeof(notify.info.version));
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		}
		pthread_mutex_unlock(&g_btMgr.mutex);
		break;
	}

	case HSVC_BT_MSG_OPEN_RADIO_FREQ: {
		ret = hudi_bluetooth_rf_on(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		BTPropertyOnOffSaveRequest(1);
		break;
	}

	case HSVC_BT_MSG_CLOSE_RADIO_FREQ: {
		ret = hudi_bluetooth_rf_off(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		BTInquiryDeviceListReset();
		BTPropertyOnOffSaveRequest(0);
		/* change its staus */
		BTSaveDeviceListItemDisconnect();
		BTVideoDelayMsZero();
		break;
	}

	case HSVC_BT_MSG_SEARCH_DEVICE: {
		ret = hudi_bluetooth_scan_async(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		BTInquiryDeviceListReset();
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_ABORT_SEARCH_DEVICE: {
		ret = hudi_bluetooth_scan_abort(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_DISCONNECT_DEVICE: {
		hudi_bluetooth_status_e pre_st = HUDI_BLUETOOTH_STATUS_NONE;
		(void)hudi_bluetooth_status_get(g_btMgr.handle, &pre_st);
		ret = hudi_bluetooth_disconnect(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_CONNECT_DEVICE: {
		HsvcBtDeviceReq * req = (HsvcBtDeviceReq*)msg->data;
		ret = hudi_bluetooth_connect(g_btMgr.handle, req->mac);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_RECONNECT_DEVICE:{
		hudi_bluetooth_status_e pre_st = HUDI_BLUETOOTH_STATUS_NONE;
		(void)hudi_bluetooth_status_get(g_btMgr.handle, &pre_st);
		ret = hudi_bluetooth_reconnect(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_IGNORE_DEVICE: {
		HsvcBtDeviceReq *req = (HsvcBtDeviceReq*)msg->data;
		hudi_bluetooth_device_t res = { 0 };
		BTSaveDeviceListIgnore(req);
		memcpy(res.mac, req->mac, sizeof(req->mac));
		memcpy(res.name, req->name, sizeof(req->name));
		BTSaveDeviceListItemRemove(&res);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_IGNORE_PHONE: {
		hudi_bluetooth_ignore(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_IGNORE_HID_PHONE: {
		hudi_bluetooth_hid_device_delete(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_LOCALNAME: {
		char * respName = (char *)malloc(32);
		if(!respName)
			break;
		hudi_bluetooth_localname_get(g_btMgr.handle, respName);
		Response response = { .data = (void *)respName, .len = 32 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_LOCALNAME: {
		char * req = (char*)msg->data;
		ret = hudi_bluetooth_localname_set(g_btMgr.handle, req);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_SLAVE_MODE: {
		uint8_t btFullSignalCh[10] = {0};
		uint8_t btEmpSignalCh[10] = {0};
		memset(btFullSignalCh, 0xff, sizeof(btFullSignalCh));
		hudi_bluetooth_signal_channel_get(g_btMgr.handle, g_btDefSignalCh);
		if (memcmp(g_btDefSignalCh, btFullSignalCh, sizeof(btFullSignalCh))
			&& memcmp(btEmpSignalCh, g_btDefSignalCh, sizeof(g_btDefSignalCh))) {
			/* Set FullSignal Ch Bitmap param when into slave mode */
			hudi_bluetooth_signal_channel_set(g_btMgr.handle, btFullSignalCh);
		}
		hudi_bluetooth_ignore(g_btMgr.handle);
		ret = hudi_bluetooth_mode_switch(g_btMgr.handle, HUDI_BLUETOOTH_MODE_SLAVE);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);

		SndGpioMuteSet(false);
		break;
	}

	case HSVC_BT_MSG_SET_MASTER_MODE: {
		uint8_t btFullSignalCh[10] = {0};
		uint8_t btEmpSignalCh[10] = {0};
		memset(btFullSignalCh, 0xff, sizeof(btFullSignalCh));
		if (memcmp(btFullSignalCh, g_btDefSignalCh, sizeof(g_btDefSignalCh))
			&& memcmp(btEmpSignalCh, g_btDefSignalCh, sizeof(g_btDefSignalCh)) ) {
			/* set btDefSignal Ch Bitmap Param when exit slave mode */
			hudi_bluetooth_signal_channel_set(g_btMgr.handle,g_btDefSignalCh);
		}
		ret = hudi_bluetooth_mode_switch(g_btMgr.handle, HUDI_BLUETOOTH_MODE_MASTER);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);

		SndGpioMuteSet(true);
		break;
	}

	case HSVC_BT_MSG_GET_MODE: {
		hudi_bluetooth_mode_e mode;
		hudi_bluetooth_mode_get(g_btMgr.handle, &mode);
		HsvcBtMode btMode = mode;
		Response response = { .data = (void *)btMode, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_STATUS: {
		hudi_bluetooth_status_e status = HUDI_BLUETOOTH_STATUS_NONE;
		(void)hudi_bluetooth_status_get(g_btMgr.handle, &status);
		HsvcBtModuleStatus btStatus = (HsvcBtModuleStatus)status;
		Response response = { .data = (void *)btStatus, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_SPP_CONNECTED: {
		HsvcBtSppUuid *sppUuid = malloc(sizeof(*sppUuid));
		if (sppUuid == NULL) {
			Response response = { .data = (void *)(intptr_t)-ENOMEM, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}

		*sppUuid = BTSppUuidGet();
		Response response = { .data = (void *)sppUuid, .len = sizeof(*sppUuid) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_EBIKE_METER_STATUS: {
		HsvcBtEbikeMeterStatus *status = malloc(sizeof(*status));
		if (status == NULL) {
			Response response = { .data = (void *)(intptr_t)-ENOMEM, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		if (!BTEbikeMeterStatusGet(status)) {
			free(status);
			Response response = { .data = (void *)(intptr_t)-ENOENT, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		Response response = { .data = (void *)status, .len = sizeof(*status) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_EBIKE_LED_STATUS: {
		HsvcBtEbikeLedStatus *status = malloc(sizeof(*status));
		if (status == NULL) {
			Response response = { .data = (void *)(intptr_t)-ENOMEM, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		if (!BTEbikeLedStatusGet(status)) {
			free(status);
			Response response = { .data = (void *)(intptr_t)-ENOENT, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		Response response = { .data = (void *)status, .len = sizeof(*status) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_OTA_CHECK: {
		const char *input_path = NULL;
		HsvcBtOtaCheckResp *resp = NULL;
		char found_path[512] = { 0 };
		int find_ret;

		if (msg->data && msg->len >= sizeof(HsvcBtOtaReq)) {
			HsvcBtOtaReq *req = (HsvcBtOtaReq *)msg->data;
			if (req->path[0] != '\0')
				input_path = req->path;
		}

		find_ret = BTOtaFindFirmware(input_path, found_path, sizeof(found_path));
		if (find_ret != 0) {
			hsvc_log(HSVC_LL_WARNING, "[BT] ota check failed: %d\n", find_ret);
			/* 分配响应结构体传递错误信息，避免无效指针 */
			resp = (HsvcBtOtaCheckResp *)malloc(sizeof(*resp));
			if (!resp) {
				Response response = { .data = (void *)(intptr_t)-ENOMEM, .len = 0 };
				SAMGR_SendResponse(msg, &response);
				break;
			}
			resp->result = find_ret;
			resp->path[0] = '\0';
			Response response = { .data = (void *)resp, .len = sizeof(*resp) };
			SAMGR_SendResponse(msg, &response);
			break;
		}

		resp = (HsvcBtOtaCheckResp *)malloc(sizeof(*resp));
		if (!resp) {
			Response response = { .data = (void *)(intptr_t)-ENOMEM, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memset(resp, 0, sizeof(*resp));
		snprintf(resp->path, sizeof(resp->path), "%s", found_path);
		hsvc_log(HSVC_LL_NOTICE, "[BT] ota check found firmware '%s'\n", resp->path);

		Response response = { .data = (void *)resp, .len = sizeof(*resp) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_OTA_UPGRADE: {
		const char *path = NULL;
		uint8_t *fw_data = NULL;
		uint32_t fw_len = 0;
		int read_ret;
		BTOtaUpgradeCtx *ctx = NULL;
		pthread_t tid;
		pthread_attr_t attr;

		pthread_mutex_lock(&g_btMgr.mutex);
		if (g_btOtaCtx != NULL) {
			pthread_mutex_unlock(&g_btMgr.mutex);
			hsvc_log(HSVC_LL_WARNING, "[BT] ota upgrade already in progress\n");
			ret = -EBUSY;
			Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		pthread_mutex_unlock(&g_btMgr.mutex);

		if (msg->data && msg->len >= sizeof(HsvcBtOtaReq)) {
			HsvcBtOtaReq *req = (HsvcBtOtaReq *)msg->data;
			if (req->path[0] != '\0')
				path = req->path;
		}

		if (!path) {
			hsvc_log(HSVC_LL_WARNING, "[BT] ota upgrade failed: no path provided\n");
			ret = -EINVAL;
			Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}

		read_ret = BTReadFirmwareFile(path, &fw_data, &fw_len);
		if (read_ret != 0) {
			hsvc_log(HSVC_LL_WARNING, "[BT] ota read firmware '%s' failed: %d\n", path, read_ret);
			ret = read_ret;
			Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}

		ctx = (BTOtaUpgradeCtx *)malloc(sizeof(*ctx));
		if (!ctx) {
			free(fw_data);
			ret = -ENOMEM;
			Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memset(ctx, 0, sizeof(*ctx));
		ctx->data = fw_data;
		ctx->len = fw_len;

		pthread_mutex_lock(&g_btMgr.mutex);
		g_btOtaCtx = ctx;
		pthread_mutex_unlock(&g_btMgr.mutex);

		pthread_attr_init(&attr);
		pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
		if (pthread_create(&tid, &attr, BTOtaUpgradeThread, ctx) != 0) {
			pthread_attr_destroy(&attr);
			hsvc_log(HSVC_LL_WARNING, "[BT] ota upgrade thread create failed\n");
			pthread_mutex_lock(&g_btMgr.mutex);
			g_btOtaCtx = NULL;
			pthread_mutex_unlock(&g_btMgr.mutex);
			free(ctx->data);
			free(ctx);
			ret = -EIO;
			Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		pthread_attr_destroy(&attr);

		hsvc_log(HSVC_LL_NOTICE, "[BT] ota upgrade started, size=%u\n", (unsigned)fw_len);
		ret = 0;
		Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

#if defined(CONFIG_HSVC_BT_HBT_USB)
	case HSVC_BT_MSG_GET_HID_STATUS: {
		hudi_bluetooth_hid_device_status_e hidStatus = HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED;
		if (!g_btMgr.handle) {
			BT_HID_TRACE_LOG(HSVC_LL_WARNING, "[BT_HID_TRACE] GET_HID_STATUS ignored: handle is null");
		} else {
			ret = hudi_bluetooth_hid_device_status_get(g_btMgr.handle, &hidStatus);
			BT_HID_TRACE_LOG(HSVC_LL_NOTICE, "[BT_HID_TRACE] GET_HID_STATUS ret=%d status=%d", ret, (int)hidStatus);
		}
		Response response = { .data = (void *)hidStatus, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

#endif

	case HSVC_BT_MSG_GET_SAVED_DEVICE_LIST: {
		HsvcBtGetDeviceListResp *resp = BTGetDeviceListinfo(&g_btMgr.saveListHead);
		if(!resp)
			break;
		int itemNum = resp->num;
		Response response = { .data = (void *)resp, .len = sizeof(HsvcBtGetDeviceListResp) + itemNum * sizeof(HsvcBtDeviceItem) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_INQUIRY_DEVICE_LIST: {
		HsvcBtGetDeviceListResp *resp = BTGetDeviceListinfo(&g_btMgr.inqListHead);
		if(!resp)
			break;
		int itemNum = resp->num;
		Response response = { .data = (void *)resp, .len = sizeof(HsvcBtGetDeviceListResp) + itemNum * sizeof(HsvcBtDeviceItem) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_VOLUME: {
		int vol = (int)msg->data;
		ret = hudi_bluetooth_volume_set(g_btMgr.handle, vol);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_VOLUME: {
		int vol = 0;
		ret = hudi_bluetooth_volume_get(g_btMgr.handle, &vol);
		Response response = { .data = (void *)vol, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_DAC_GAIN: {
		int gain = (int)msg->data;
		ret = hudi_bluetooth_dac_set(g_btMgr.handle, (uint8_t)gain);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_GET_DAC_GAIN: {
		int gain = 0;
		ret = hudi_bluetooth_dac_get(g_btMgr.handle, &gain);
		Response response = { .data = (void *)gain, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_SET_AUDIO_INPUT_CH: {
		HsvcBtAudioChannel hsvcChan = (HsvcBtAudioChannel)msg->data;
		hudi_bluetooth_audio_ch_e hudiChan;
		if (HSVC_BT_AUDIO_CH_LINEIN == hsvcChan)
			hudiChan = HUDI_BLUETOOTH_AUDIO_CH_LINEIN;
		else
			hudiChan = HUDI_BLUETOOTH_AUDIO_CH_SPDIF;
		ret = hudi_bluetooth_audio_input_ch_set(g_btMgr.handle, hudiChan);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_AUDIO_INPUT_CH: {
		hudi_bluetooth_audio_ch_e hudiChan;
		HsvcBtAudioChannel hsvcChan;
		ret = hudi_bluetooth_audio_input_ch_get(g_btMgr.handle, &hudiChan);
		if (HUDI_BLUETOOTH_AUDIO_CH_LINEIN == hudiChan)
			hsvcChan = HSVC_BT_AUDIO_CH_LINEIN;
		else
			hsvcChan = HSVC_BT_AUDIO_CH_SPDIF;
		Response response = { .data = (void *)hsvcChan, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_EXTIO_FUNC: {
		int pinpad;
		hudi_bluetooth_extio_func_e func;
		HsvcBtExtioFuncReq *req = (HsvcBtExtioFuncReq*)msg->data;
		pinpad = req->extio;
		func = req->func;
		ret = hudi_bluetooth_extio_func_set(g_btMgr.handle, pinpad, func);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_EXTIO_OUTPUT: {
		int pinpad;
		int value;
		HsvcBtExtioItem *req = (HsvcBtExtioItem*)msg->data;
		pinpad = req->extio;
		value = req->value;
		ret = hudi_bluetooth_extio_output(g_btMgr.handle, pinpad, value);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_EXTIO_INPUT_STATUS: {
		int pinpad;
		int value;
		pinpad = (int)msg->data;
		ret = hudi_bluetooth_extio_input(g_btMgr.handle, pinpad, &value);
		Response response = { .data = (void *)value, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_AUDIO_OUTPUT_CTRL: {
		HsvcBtAudioCtrl audioCtrl = (int)msg->data;
		ret = hudi_bluetooth_audio_output_ctrl(g_btMgr.handle, audioCtrl);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_STANDBY_ENTER: {
		/* bluetooth standby prepare etc...*/
		ret = hudi_bluetooth_rf_off(g_btMgr.handle);
		ret |= hudi_bluetooth_standby_enter(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_SIGNAL_CHANNEL: {
		char * bitMap = (char *)msg->data;
		ret = hudi_bluetooth_signal_channel_set(g_btMgr.handle, bitMap);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_SIGNAL_CHANNEL: {
		char *bitMap = (char *)malloc(10);
		if (!bitMap)
			return false;
		ret = hudi_bluetooth_signal_channel_get(g_btMgr.handle, bitMap);
		Response response = { .data = (void *)bitMap, .len = 10 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_BACKLIGHT_ONOFF: {
		BTGetExtioBacklightParam(&g_btBacklightPinnum);
		if (g_btBacklightPinnum == -1)
			return false;

		int onoff = (HsvcBtExtioItem*)msg->data;
		int duty = onoff == 0 ? 0 : 100;
		ret = hudi_bluetooth_extio_pwm_set(g_btMgr.handle, g_btBacklightPinnum, 10, duty);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_EXTIO_PWM: {
		HsvcBtExtioPwmReq *req = (HsvcBtExtioPwmReq *)msg->data;
		if (!req) {
			ret = -EINVAL;
		} else {
			ret = hudi_bluetooth_extio_pwm_set(g_btMgr.handle, req->pinpad, req->freq, req->duty);
		}
		Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_GET_INFO: {
		HsvcBtGetInfoResp *resp = (HsvcBtGetInfoResp*)malloc(sizeof(HsvcBtGetInfoResp));
		ret = hudi_bluetooth_mac_addr_get(g_btMgr.handle, resp->mac);
		Response response = { .data = (void *)resp, .len = sizeof(HsvcBtGetInfoResp) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_RF_ON: {
		ret = hudi_bluetooth_rf_on(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_RF_OFF: {
		ret = hudi_bluetooth_rf_off(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_HID_CONFIG: {
		ret = BTHidSetConfig();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SPP_WRITE: {
		HsvcBtSppData *req = (HsvcBtSppData *)msg->data;
		hsvc_log(HSVC_LL_NOTICE, "BT: SPP Write len=%d\n", req->length);
		ret = hudi_bluetooth_spp_write(g_btMgr.handle, req->buf, req->length);
		if (ret != 0) {
			hsvc_log(HSVC_LL_ERROR, "BT: SPP Write failed: %d\n", ret);
		}
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_START_CAST_HID_SVC: {
		ret = BTHidStartService((int)msg->data);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_STOP_CAST_HID_SVC: {
		ret = BTHidStopService();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_INIT_CAST_HID_SVC: {
		BTHidInitService();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_DEINIT_CAST_HID_SVC: {
		BTHidDeinitService();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_HID_EVT_CB: {
		HsvcBtGetHidEvtCbResp *resp = (HsvcBtGetHidEvtCbResp *)malloc(sizeof(HsvcBtGetHidEvtCbResp)); 
		if (!resp)
			break;
		resp->eventCallback = BTHidEventCallback;
		Response response = { .data = (void *)resp, .len = sizeof(HsvcBtGetHidEvtCbResp) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_RECONNECT: {
		hudi_bluetooth_status_e pre_st = HUDI_BLUETOOTH_STATUS_NONE;
		(void)hudi_bluetooth_status_get(g_btMgr.handle, &pre_st);
		ret = hudi_bluetooth_reconnect(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_DIAL: {
		UNTESTED();
		const HsvcBtDialReq* req = (const HsvcBtDialReq*)msg->data;
		ret = Fake__BtDial(req);
		Response response = { .data = (void*)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_HANG_UP: {
		UNTESTED();
		ret = Fake__BtHangUp();
		Response response = { .data = (void*)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	
	case HSVC_BT_MSG_ANSWER_CALL: {
		UNTESTED();
		ret = Fake__BtAnswerCall();
		Response response = { .data = (void*)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_GET_CALL_STATUS: {
		int *resp = (int *)malloc(sizeof(int)); 
		if (!resp) {
			return false;
		}
		*resp = Fake__BtGetCallStatus(); 
		Response response = { .data = (void *)resp, .len = sizeof(int)};
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_MUSIC_PLAY_CTRL:
	{
		UNTESTED();
		ret = Fake__BtMusicPlayCtrl(msg);
		Response response = { .data = (void*)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SYNC_CONTACTS: {
		UNTESTED();
		ret = Fake__BtSyncContacts(msg);
		if (ret != 0) {
			Response response = { .data = (void*)0, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}
	case HSVC_BT_MSG_GET_DEVICE_INFO:
	{
#ifdef CONFIG_HSVC_BT_AC6966YY
		ret = BtGetDeviceInfo(msg);
#else
		UNTESTED();
		ret = Fake__BtGetDeviceInfo(msg);
#endif
		if (ret != 0) {
			Response response = { .data = (void*)0, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}

	case HSVC_BT_MSG_GET_MUSIC_INFO:{
		UNTESTED();
		ret = Fake__BtGetMusicInfo(msg);
		if (ret != 0) {
			Response response = { .data = (void*)0, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}

	case HSVC_BT_MSG_GET_VOICE_TO_PHONE:
	{
		UNTESTED();
		ret = Fake__BtGetVoiceToPhone(msg);
		Response response = { .data = (void*)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_SET_VOICE_TO_PHONE: 
	{
		UNTESTED();
		ret = Fake__BtSetVoiceToPhone(msg);
		Response response = { .data = (void*)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_GET_CALL_LOG:
	{
		UNTESTED();
		ret = Fake__BtGetCallLog(msg);
		if (ret != 0) {
			Response response = { .data = (void*)0, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}

	case HSVC_BT_MSG_GET_MUSIC_LYRIC:
	{
		UNTESTED();
		ret = Fake__BtGetMusicLyric(msg);
		if (ret != 0) {
			Response response = { .data = (void*)0, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}

	case HSVC_BT_MSG_GET_PHONENUMBER: {
		hudi_bluetooth_phone_number_t *hudi_number = NULL;
		HsvcBtPhoneNumberResp *resp = NULL;
		size_t response_len = 0;

		ret = hudi_bluetooth_phone_number_get(g_btMgr.handle, &hudi_number);
		if (ret == 0 && hudi_number != NULL)
			resp = BtPhoneNumberRespCreate(hudi_number, &response_len);

		if (resp != NULL) {
			Response response = {
				.data = (void *)resp,
				.len = response_len,
			};
			SAMGR_SendResponse(msg, &response);
		} else {
			if (ret == 0)
				ret = -ENOMEM;
			Response response = { .data = NULL, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}

		/* Keep the HUDI result alive until the response has been handed to SAMGR. */
		free(hudi_number);
		break;
	}

	case HSVC_BT_MSG_DTMF_SEND: {
		UNTESTED();
		char * ch = (char *)msg->data;
		ret = hudi_bluetooth_dtmf_send(g_btMgr.handle, ch[0]);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_APP_TASK_MODE: {
		UNTESTED();
		ret = Fake__BtSetAppTaskMode(msg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_SET_CALLING_SCO_REPORT: {
		int sco = (int)msg->data;
		ret = hudi_bluetooth_calling_sco_report_set(g_btMgr.handle, sco);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_GET_CALLING_SCO_STATUS: {
		HsvcBtCallingScoStatus *resp = (HsvcBtCallingScoStatus *)malloc(sizeof(HsvcBtCallingScoStatus));
		if (!resp) {
			return false;
		}
		hudi_bluetooth_calling_sco_status_e sco = HUDI_BLUETOOTH_CALLING_SCO_STATUS_DISCONNECTED;
		if (hudi_bluetooth_calling_sco_status_get(g_btMgr.handle, &sco) == 0 &&
		    sco == HUDI_BLUETOOTH_CALLING_SCO_STATUS_CONNECTED)
			*resp = HSVC_BT_CALLING_SCO_BT;
		else
			*resp = HSVC_BT_CALLING_SCO_PHONE;
		Response response2 = { .data = (void *)resp, .len = sizeof(*resp) };
		SAMGR_SendResponse(msg, &response2);
		break;
	}
	case HSVC_BT_MSG_GET_DATE_TIME: {
		ret = BtGetDateTime(msg);
		if (ret != 0) {
			Response response = { .data = (void*)0, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}
	case HSVC_BT_MSG_SET_SOC_DATE_TIME: {
		ret = BtSetSocDateTime(msg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_GET_SOC_DATE_TIME: {
		ret = BtGetSocDateTime(msg);
		if (ret != 0) {
			Response response = { .data = NULL, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}
	case HSVC_BT_MSG_FMTX_ONOFF: {
		bool onoff = (bool)msg->data;
		ret = hudi_bluetooth_fmtx_on_set(g_btMgr.handle, onoff);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_MUTE_SET: {
		bool onoff = (bool)msg->data;
		ret = hudi_bluetooth_mute_set(g_btMgr.handle, onoff);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_FMTX_SET_FREQUENCY: {
		uint16_t frequency = (uint16_t)msg->data;
		ret = hudi_bluetooth_fmtx_frequency_set(g_btMgr.handle, frequency);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_FMTX_SET_POWER: {
		uint8_t power = (uint8_t)msg->data;
		ret = hudi_bluetooth_fmtx_power_set(g_btMgr.handle, power);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_POWER_OFF: {
		ret = hudi_bluetooth_power_off(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_SET_SPP_RX_CB: {
		HsvcBtSetSppRxCbReq *req = (HsvcBtSetSppRxCbReq *)msg->data;
		g_btMgr.sppRxPacket = req->sppRxPacket;
		Response response = { .data = (void *)0, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_MUSIC_TRACK_DETIALS_ENABLED: {
		uint8_t enable = (uint8_t)msg->data;
		ret = hudi_bluetooth_report_music_track_detials_enabled_set(g_btMgr.handle, enable);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	} 
	case HSVC_BT_MSG_SPEAKERPHONE_ENABLED: {
		ret = hudi_bluetooth_calling_sco_status_set(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_BT_REBOOT: {
		ret = hudi_bluetooth_reboot(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_BT_EQ_MODE_SET: {
		hudi_bluetooth_fmrx_dac_eq_mode_e eq_mode;
		eq_mode = (uint8_t)msg->data;
		ret = hudi_bluetooth_fmrx_dac_eq_mode_set(g_btMgr.handle, eq_mode);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_BT_HID_RF_ON: {
		ret = hudi_bluetooth_hid_rf_on(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_BT_HID_RF_OFF: {
		ret = hudi_bluetooth_hid_rf_off(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_BT_SHUTDOWN_ACK: {
		ret = hudi_bluetooth_bt_shutdown_ack(g_btMgr.handle);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_AUDIO_PATH_SET: {
		hudi_bluetooth_audio_path_e path = (hudi_bluetooth_audio_path_e)msg->data;
		ret = hudi_bluetooth_audio_path_set(g_btMgr.handle, path);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_BT_MSG_AUDIO_PATH_GET: {
		hudi_bluetooth_audio_path_e path;
		ret = hudi_bluetooth_audio_path_get(g_btMgr.handle, &path);
		Response response = { .data = (void *)path, .len = sizeof(hudi_bluetooth_audio_path_e) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_BACKDET_GET: {
		hudi_bluetooth_backdet_status_e backdet;
		ret = hudi_bluetooth_backdet_get(g_btMgr.handle, &backdet);
		Response response = { .data = (void *)(uintptr_t)backdet, .len = sizeof(char) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_BT_MSG_RFCOM_CONNECT_MODE_SET: {
		HsvcBtRfcomConnectMode mode = (HsvcBtRfcomConnectMode)msg->data;
		hudi_bluetooth_rfcom_connect_mode_e hudi_mode;
		ret = BtMapRfcomConnectMode(mode, &hudi_mode);
		if (ret == 0)
			ret = hudi_bluetooth_rfcom_connect_mode_set(g_btMgr.handle, hudi_mode);
		Response response = { .data = (void *)ret, .len = 0 };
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

static Service g_btService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_btService);
	hsvc_log(HSVC_LL_INFO, "Register BT Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
static int TestOnOffNotify(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	Request request = {0};
	if (argc >= 2) {
		if (atoi(argv[1]) == 1)
			request.msgId = HSVC_BT_MSG_RF_ON;
		else
			request.msgId = HSVC_BT_MSG_RF_OFF;
	}
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
}

static int TestGetVer(int argc, char *argv[])
{
	char btVersion[32] = {0};
	if (g_btMgr.handle) {
		hudi_bluetooth_firmware_ver_get(g_btMgr.handle, btVersion);
		hsvc_log(HSVC_LL_NOTICE, "BTFirmwareVersion: %s", btVersion);
	}
}

#include <kernel/lib/console.h>
CONSOLE_CMD(bt, NULL, NULL, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(btonoff, "bt", TestOnOffNotify, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(btversion, "bt", TestGetVer, CONSOLE_CMD_MODE_SELF, "bt")
#endif

#if 1
static int BtNotifyTestCallTerminated(int argc, char *argv[])
{
	UNTESTED();
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_BT_NOTIFY_CALL_TERMINATED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int BtNotifyTestIncomingCall(int argc, char *argv[])
{
	UNTESTED();
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_BT_NOTIFY_INCOMING_CALL;
	strncpy(notify.call.number, "114514", sizeof(notify.call.number));
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int BtNotifyTestOutgoingCall(int argc, char *argv[])
{
	UNTESTED();
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_BT_NOTIFY_OUTGOING_CALL;
	strncpy(notify.call.number, "114514", sizeof(notify.call.number));
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int BtNotifyTestAnswerCall(int argc, char *argv[])
{
	UNTESTED();
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_BT_NOTIFY_ANSWER_CALL;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int BtNotifyTestContactsUpdated(int argc, char *argv[])
{
	UNTESTED();
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	HsvcBtNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_BT_NOTIFY_CONTACTS_UPDATED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int BtNotifyTestMusicInfoUpdated(int argc, char* argv[])
{
	UNTESTED();
	static const char name[] = "What A Wonderful World";
	static const char singer[] = "Louis Armstrong";
	static const char album[] = "All Time Greatest Hits";

	size_t name_len = strlen(name);
	size_t singer_len = strlen(singer);
	size_t album_len = strlen(album);
	size_t total_len = (name_len + 1) + (singer_len + 1) + (album_len + 1);

	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	size_t total_size = sizeof(HsvcBtNotifyTopic) + total_len;
	HsvcBtNotifyTopic* notify = (HsvcBtNotifyTopic*)malloc(total_size);
	if (notify == NULL)
		return -1;
	memset(notify, 0, total_size);

	size_t name_offset = 0;
	size_t singer_offset = name_offset + name_len + 1;
	size_t album_offset = singer_offset + singer_len + 1;

	notify->notifyType = HSVC_BT_NOTIFY_MUSIC_INFO_UPDATED;
	notify->musicInfo.len = total_len;
	notify->musicInfo.nameOffset = name_offset;
	notify->musicInfo.singerOffset = singer_offset;
	notify->musicInfo.albumOffset = album_offset;
	strncpy(notify->musicInfo.buf + name_offset, name, name_len + 1);
	strncpy(notify->musicInfo.buf + singer_offset, singer, singer_len + 1);
	strncpy(notify->musicInfo.buf + album_offset, album, album_len + 1);

	SAMGR_PublishDirect(&topic, (uint8_t*)notify, total_size);
	return 0;
}

static int BtNotifyTestMusicLyricUpdated(int argc, char* argv[])
{
	UNTESTED();
	static const char lyric[] = "I see trees of green, red roses too";
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	size_t lyric_len = strlen(lyric);
	size_t total_size = sizeof(HsvcBtNotifyTopic) + lyric_len + 1;

	HsvcBtNotifyTopic* notify = (HsvcBtNotifyTopic*)malloc(total_size);
	if (notify == NULL)
		return -1;
	memset(notify, 0, total_size);

	notify->notifyType = HSVC_BT_NOTIFY_MUSIC_LYRIC_UPDATED;
	notify->lyric.len = lyric_len + 1;
	strncpy(notify->lyric.lyric, lyric, notify->lyric.len);

	SAMGR_PublishDirect(&topic, (uint8_t*)notify, total_size);
	return 0;
}

static int BtTestSetAppTaskMode(int argc, char* argv[])
{
	UNTESTED();
	if (argc < 2) {
		printf("Usage: bt_set_app_task_mode <mode>\n");
		return -1;
	}
	int mode = atoi(argv[1]);
	Request msg = {0};
	msg.data = (void *)(intptr_t)mode;
	return Fake__BtSetAppTaskMode(&msg);
}

static int BtTestHidDeviceDisconnect(int argc, char* argv[])
{
	hudi_bluetooth_hid_device_disconnect(g_btMgr.handle);
	return 0;
}

static int BtTestHidRf(int argc, char* argv[])
{
	if (argc < 2) {
		printf("Usage: hid_rf <0|1>\n");
		return -1;
	}

	if (atoi(argv[1]))
		return hudi_bluetooth_hid_rf_on(g_btMgr.handle);

	return hudi_bluetooth_hid_rf_off(g_btMgr.handle);
}

static int BtTestHidDeviceDelete(int argc, char* argv[])
{
	hudi_bluetooth_hid_device_delete(g_btMgr.handle);
	return 0;
}
#if defined(CONFIG_HSVC_BT_HBT_USB)
static void BtHidStatusGetCallback(const Request *request, const Response *response)
{
	int status = (int)response->data;
	const char *status_str = "unknown";
	(void)request;

	if (status == HUDI_BLUETOOTH_HID_DEVICD_STATUS_CONNECTED) {
		status_str = "connected";
	} else if (status == HUDI_BLUETOOTH_HID_DEVICE_STATUS_DISCONNECTED) {
		status_str = "disconnected";
	}

	BT_HID_TRACE_LOG(HSVC_LL_NOTICE, "[BT_HID_TRACE] cmd hid_status_get: status=%d(%s)", status, status_str);
}

static int BtHidStatusGetCmd(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	Request request = {0};
	int ret;
	(void)argc;
	(void)argv;

	request.msgId = HSVC_BT_MSG_GET_HID_STATUS;
	ret = SAMGR_SendRequestSync((const Identity *)&id, &request, BtHidStatusGetCallback);
	if (ret != 0) {
		BT_HID_TRACE_LOG(HSVC_LL_ERROR, "[BT_HID_TRACE] cmd hid_status_get request failed: ret=%d", ret);
		return ret;
	}
	return 0;
}

/*
 * Manual BLE HID radio bring-up (same path as BTHidInitService after disc/name setup).
 * Use when auto hid_rf_on returned early (e.g. deferred) or after Classic reset for retry.
 */
static int BtHidRfOnCmd(int argc, char *argv[])
{
	int ret;
	(void)argc;
	(void)argv;

	if (!g_btMgr.handle) {
		hsvc_log(HSVC_LL_ERROR, "bt_hid_rf_on: no bluetooth handle (BT not attached?)\n");
		return -ENODEV;
	}
	ret = hudi_bluetooth_hbt_usb_hid_rf_on_ex(g_btMgr.handle);
	if (ret == HUDI_BLUETOOTH_HID_RF_ON_DEFERRED)
		hsvc_log(HSVC_LL_NOTICE, "bt_hid_rf_on: ret=%d (DEFERRED, will complete on Classic/audio window)\n", ret);
	else if (ret != 0)
		hsvc_log(HSVC_LL_WARNING, "bt_hid_rf_on: ret=%d\n", ret);
	else
		hsvc_log(HSVC_LL_NOTICE, "bt_hid_rf_on: ret=0 OK\n");
	BT_HID_TRACE_LOG(HSVC_LL_NOTICE, "[BT_HID_TRACE] cmd bt_hid_rf_on: ret=%d", ret);
	return ret;
}

static int BtHidRfOffCmd(int argc, char *argv[])
{
	int ret;
	(void)argc;
	(void)argv;

	if (!g_btMgr.handle) {
		hsvc_log(HSVC_LL_ERROR, "bt_hid_rf_off: no bluetooth handle\n");
		return -ENODEV;
	}
	ret = hudi_bluetooth_hid_rf_off(g_btMgr.handle);
	hsvc_log(HSVC_LL_NOTICE, "bt_hid_rf_off: ret=%d\n", ret);
	BT_HID_TRACE_LOG(HSVC_LL_NOTICE, "[BT_HID_TRACE] cmd bt_hid_rf_off: ret=%d", ret);
	return ret;
}

/*
 * Clear HUDI HBT USB Classic autoreconnect saved list (autoreconnect_list.conf / last_bt_device.conf).
 * Does not remove phone-side bond; does not require BT handle if files are on LFS.
 */
static int BtAutoreconnectClearCmd(int argc, char *argv[])
{
	int ret;
	(void)argc;
	(void)argv;

	ret = hudi_bluetooth_hbt_usb_autoreconnect_saved_clear();
	if (ret != 0)
		hsvc_log(HSVC_LL_WARNING, "bt_autoreconnect_clear: ret=%d\n", ret);
	else
		hsvc_log(HSVC_LL_NOTICE, "bt_autoreconnect_clear: OK (saved autoreconnect list removed)\n");
	return ret;
}

static int BtSingleBondCmd(int argc, char *argv[])
{
	int enable;
	int ret;

	if (argc < 2) {
		int cur = 0;

		if (hudi_bluetooth_hbt_usb_single_bond_get(&cur) != 0)
			return -1;
		hsvc_log(HSVC_LL_NOTICE, "bt single_bond: current=%d (0=all bonds, 1=one bond only)\n", cur);
		return 0;
	}

	enable = atoi(argv[1]);
	ret = hudi_bluetooth_hbt_usb_single_bond_set(enable);
	if (ret != 0)
		hsvc_log(HSVC_LL_WARNING, "bt single_bond: set %d failed ret=%d\n", enable, ret);
	else
		hsvc_log(HSVC_LL_NOTICE, "bt single_bond: set to %d\n", enable ? 1 : 0);
	return ret;
}
#endif /* CONFIG_HSVC_BT_HBT_USB */

#include <kernel/lib/console.h>
CONSOLE_CMD(bt, NULL, NULL, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(call_terminated, "bt", BtNotifyTestCallTerminated, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(incoming_call, "bt", BtNotifyTestIncomingCall, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(outgoing_call, "bt", BtNotifyTestOutgoingCall, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(answer_call, "bt", BtNotifyTestAnswerCall, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(contacts_updated, "bt", BtNotifyTestContactsUpdated, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(music_info_updated, "bt", BtNotifyTestMusicInfoUpdated, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(music_lyric_updated, "bt", BtNotifyTestMusicLyricUpdated, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(set_app_task_mode, "bt", BtTestSetAppTaskMode, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(hid_device_disconnect, "bt", BtTestHidDeviceDisconnect, CONSOLE_CMD_MODE_SELF, "bt")
CONSOLE_CMD(hid_rf, "bt", BtTestHidRf, CONSOLE_CMD_MODE_SELF, "bt hid rf <0|1>")
CONSOLE_CMD(hid_device_delete, "bt", BtTestHidDeviceDelete, CONSOLE_CMD_MODE_SELF, "bt")
#if defined(CONFIG_HSVC_BT_HBT_USB)
CONSOLE_CMD(hid_status_get, "bt", BtHidStatusGetCmd, CONSOLE_CMD_MODE_SELF, "get HID connection status")
CONSOLE_CMD(hid_rf_on, "bt", BtHidRfOnCmd, CONSOLE_CMD_MODE_SELF, "manual hudi_bluetooth_hid_rf_on (BLE HID stack)")
CONSOLE_CMD(hid_rf_off, "bt", BtHidRfOffCmd, CONSOLE_CMD_MODE_SELF, "manual hudi_bluetooth_hid_rf_off")
CONSOLE_CMD(autoreconnect_clear, "bt", BtAutoreconnectClearCmd, CONSOLE_CMD_MODE_SELF,
	"clear HUDI Classic autoreconnect saved list (LFS conf files + RAM)")
CONSOLE_CMD(single_bond, "bt", BtSingleBondCmd, CONSOLE_CMD_MODE_SELF,
	"single bond policy: bt single_bond <0|1> (0=keep all, 1=one phone only)")
#endif
#endif
