#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>

#include <string.h>
#ifdef __linux__
#include <ctype.h>
#include <linux/input.h>
#else
#include <linux/ctype.h>
#include <hcuapi/input.h>
#include <kernel/lib/fdt_api.h>
#endif
#include <poll.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/time.h>
#include <log_inner.h>
#include <arpa/inet.h>
#include <hsvc_property.h>

#include <hidalgo/hccast_hid.h>
#include <hccast2/hccast_mira.h>
#include <hudi/hudi_list.h>
#include <hsvc_bt.h>
#include <hsvc_cast_hid.h>
#include "cast_mira_uibc.h"
#include "cast_hid.h"

#ifndef HSVC_CAST_HID_TP_TRACE_ENABLE
#define HSVC_CAST_HID_TP_TRACE_ENABLE 0
#endif

#if HSVC_CAST_HID_TP_TRACE_ENABLE
#define CAST_HID_TP_TRACE_LOG(...) hsvc_log(HSVC_LL_NOTICE, __VA_ARGS__)
#else
#define CAST_HID_TP_TRACE_LOG(...) ((void)0)
#endif

typedef struct {
	uint32_t tpWidth;
	uint32_t tpHeight;
	uint32_t tpHorInvert;
	uint32_t tpVertInvert;
	uint32_t screenRotate;
} HidDtsInfo;

typedef struct {
	HsvcPropertyCastHidCtrlDevice dev;
	HsvcPropertyCastHidCtrlChannel channel;
} HidProp;

typedef struct
{
	unsigned int type;
	unsigned char *data;
	unsigned int len;
} HidReport;

typedef enum {
	INPUT_TYPE_KEY = 0,
	INPUT_TYPE_TP,
	INPUT_TYPE_USER,
} HidInputType;

typedef struct {
	int queueStop;
	int inputStop;
	int feedInterval;
	int devType;
	bool runningSta;
	bool touchEnable;
	bool isTpDemo;
	bool isTpmDemo;
	pthread_mutex_t mtx;
	pthread_t queueTid;
	pthread_t inputTid;
	Identity propId;
	HidDtsInfo dtsInfo;
	HidProp castHidProp;
	hudi_list_t *eventList;
	hudi_list_t *preProcList;
	HsvcCastHidServiceType svc;
	HsvcCastHidChannel ch;
	hccast_hid_event_cb eventCallback;
} HidInstance;

static HidInstance g_hidInst;

#define MAX_INPUT_DEVICES                      10
#define FIRST_REPEAT_INTERVAL                  350 //ms, the first repeated key would be generated if long pressing
#define SUBSEQUENT_REPEAT_INTERVAL             150 //ms, the subsequent repeated key would be generated if long pressing
#define INPUT_SIGNAL_PORT                      5360

static uint32_t cast_hid_get_tick_ms(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (uint32_t)(tv.tv_sec * 1000 + tv.tv_usec / 1000);
}

static int MapFuncKey(int mode)
{
	const int funcKeyMap[] = {
		[HSVC_CAST_HID_CONSUMER_QUIT] = HCCAST_HID_CONSUMER_EVT_QUIT,
		[HSVC_CAST_HID_CONSUMER_HELP] = HCCAST_HID_CONSUMER_EVT_HELP,
		[HSVC_CAST_HID_CONSUMER_VOL_DOWN] = HCCAST_HID_CONSUMER_EVT_VOLUME_DOWN,
		[HSVC_CAST_HID_CONSUMER_VOL_UP] = HCCAST_HID_CONSUMER_EVT_VOLUME_UP,
		[HSVC_CAST_HID_CONSUMER_TRACK_DEC] = HCCAST_HID_CONSUMER_EVT_TRACK_DEC,
		[HSVC_CAST_HID_CONSUMER_TRACK_INC] = HCCAST_HID_CONSUMER_EVT_TRACK_INC,
		[HSVC_CAST_HID_CONSUMER_SCAN_PREV] = HCCAST_HID_CONSUMER_EVT_SCAN_PREV,
		[HSVC_CAST_HID_CONSUMER_SCAN_NEXT] = HCCAST_HID_CONSUMER_EVT_SCAN_NEXT,
		[HSVC_CAST_HID_CONSUMER_PAUSE] = HCCAST_HID_CONSUMER_EVT_PAUSE,
		[HSVC_CAST_HID_CONSUMER_PLAY] = HCCAST_HID_CONSUMER_EVT_PLAY,
		[HSVC_CAST_HID_CONSUMER_ZOOM_IN] = HCCAST_HID_CONSUMER_EVT_ZOOM_IN,
		[HSVC_CAST_HID_CONSUMER_ZOOM_OUT] = HCCAST_HID_CONSUMER_EVT_ZOOM_OUT,
		[HSVC_CAST_HID_CONSUMER_VCR_PLUS] = HCCAST_HID_CONSUMER_EVT_VCR_PLUS,
		[HSVC_CAST_HID_CONSUMER_MODE_STEP] = HCCAST_HID_CONSUMER_EVT_MODE_STEP,
		[HSVC_CAST_HID_CONSUMER_HOME] = HCCAST_HID_CONSUMER_EVT_HOME,
		[HSVC_CAST_HID_CONSUMER_MENU] = HCCAST_HID_CONSUMER_EVT_MENU,
		[HSVC_CAST_HID_CONSUMER_ZOOM_IN2] = HCCAST_HID_CONSUMER_EVT_ZOOM_IN2,
		[HSVC_CAST_HID_CONSUMER_ZOOM_OUT2] = HCCAST_HID_CONSUMER_EVT_ZOOM_OUT2,
	};
	return mode <= HSVC_CAST_HID_CONSUMER_ZOOM_OUT2 ? funcKeyMap[mode] : HCCAST_HID_CONSUMER_EVT_QUIT;
}

static void CastHidFreeEventListNode(void *val)
{
	HidReport *report = (HidReport *)val;

	if (!val) {
		return ;
	}

	if (report->data) {
		free(report->data);
	}

	free(val);
}

#ifdef __HCRTOS__
static void CastHidDtsInfoGet(HidDtsInfo *dtsInfo)
{
	int np;
	int rotate = 0;
	np = fdt_node_probe_by_path("/hcrtos/tp-info");
	if (np >= 0) {
		fdt_get_property_u_32_index(np, "width", 0, &dtsInfo->tpWidth);
		fdt_get_property_u_32_index(np, "height", 0, &dtsInfo->tpHeight);
		fdt_get_property_u_32_index(np, "h-invert", 0, &dtsInfo->tpHorInvert);
		fdt_get_property_u_32_index(np, "v-invert", 0, &dtsInfo->tpVertInvert);
		hsvc_log(HSVC_LL_NOTICE, "TP info (%dx%d) %d %d\n", dtsInfo->tpWidth, dtsInfo->tpHeight, dtsInfo->tpHorInvert, dtsInfo->tpVertInvert);
	}

	np = fdt_node_probe_by_path("/hcrtos/rotate");
	if (np >= 0) {
		fdt_get_property_u_32_index(np, "rotate", 0, &rotate);
		dtsInfo->screenRotate = rotate;
	}
}
#else
static int GetDtsInt32(const char *path)
{
	int fd = open(path, O_RDONLY);
	int value = -1;
	if (fd >= 0) {
		uint8_t buf[4];
		if (read(fd, buf, 4) != 4) {
			close(fd);
			return value;
		}
		close(fd);
		value = (buf[0] & 0xff) << 24 | (buf[1] & 0xff) << 16 | (buf[2] & 0xff) << 8 | (buf[3] & 0xff);
	}
	return value;
}

static void CastHidDtsInfoGet(HidDtsInfo *dtsInfo)
{
	dtsInfo->tpWidth = GetDtsInt32("/proc/device-tree/tp-info/width");
	dtsInfo->tpHeight = GetDtsInt32("/proc/device-tree/tp-info/height");
	dtsInfo->tpHorInvert = GetDtsInt32("/proc/device-tree/tp-info/h-invert");
	dtsInfo->tpVertInvert = GetDtsInt32("/proc/device-tree/tp-info/v-invert");
	dtsInfo->screenRotate = GetDtsInt32("/proc/device-tree/hcrtos/rotate/rotate");
	hsvc_log(HSVC_LL_NOTICE, "TP info (%dx%d) %d %d\n", dtsInfo->tpWidth, dtsInfo->tpHeight, dtsInfo->tpHorInvert, dtsInfo->tpVertInvert);
}
#endif

static void CastHidGetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	if (msgId == HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_DEVICE) {
		g_hidInst.castHidProp.dev = (unsigned int)response->data;
	} else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_CHANNEL) {
		g_hidInst.castHidProp.channel = (unsigned int)response->data;
	}
}

static void CastHidInitProp(void)
{
	if (g_hidInst.propId.serviceId == INVALID_INDEX) {
		g_hidInst.propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	}

	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_DEVICE;
	SAMGR_SendRequestSync((const Identity*)&g_hidInst.propId, &request, CastHidGetPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_CHANNEL;
	SAMGR_SendRequestSync((const Identity*)&g_hidInst.propId, &request, CastHidGetPropertyCallback);
	return 0;
}


static void CastHidInstanceInit(void)
{
	memset(&g_hidInst, 0, sizeof(HidInstance));
	pthread_mutex_init(&g_hidInst.mtx, NULL);
	g_hidInst.propId.serviceId = INVALID_INDEX;
	g_hidInst.touchEnable = true;
	CastHidDtsInfoGet(&g_hidInst.dtsInfo);
	CastHidInitProp();
}

static int CastHidFeedInputEvent(HsvcCastHidFeedInputEventReq *evt)
{
	struct input_event in = {0};
	static uint32_t tp_feed_seq;

	if (g_hidInst.runningSta == 0)
		return -1;

	in.type = evt->type;
	in.code = evt->code;
	in.value = evt->value;
	tp_feed_seq++;
#if HSVC_CAST_HID_TP_TRACE_ENABLE
	if (tp_feed_seq <= 15U || (tp_feed_seq % 25U) == 0U) {
		CAST_HID_TP_TRACE_LOG(
			"[HID_TP_TRACE] cast_hid tp_feed#%u type=%d code=%d val=%d running=%d touchEn=%d dev=%u\n",
			(unsigned)tp_feed_seq, evt->type, evt->code, evt->value,
			(int)g_hidInst.runningSta, (int)g_hidInst.touchEnable,
			(unsigned)g_hidInst.castHidProp.dev);
	}
#endif
	hsvc_log(HSVC_LL_DEBUG, "%s %d %d %d", __func__, evt->type, evt->code, evt->value);
	if (g_hidInst.castHidProp.dev == HSVC_PROPERTY_CAST_HID_CTRL_DEVICE_TP) {
		hccast_hid_tp_feed(&in);
	} else {
		hccast_hid_mouse_feed(&in);
	}
	return 0;
}

static int CastHidFeedFuncKey(HsvcCastHidFeedFuncKeyReq *req)
{
	int evt = MapFuncKey(req->evt);
	return hccast_hid_funckey_feed(evt, req->status);
}

/*  To TP_MULTI : 
 *  retain release hid report ,retain last(updte to data) pressed hid report
 *  and abandon older pressed hid report in this time 
 * */
static int CastHidEventDequeuePreprocess(hudi_list_t **deqList)
{
	int len = 0;
	int index = 0;
	int newNodeIndex = 0;
	hudi_list_node_t *node = NULL;
	HidReport *report = NULL;
	*deqList = g_hidInst.eventList;

	if (g_hidInst.devType != HCCAST_HID_TP_MULTI)
		return 0;

	if (g_hidInst.ch != HSVC_CAST_HID_CHANNEL_BLE)
		return 0;

	if (g_hidInst.svc == HSVC_CAST_HID_SERVICE_AIR ||
		g_hidInst.svc == HSVC_CAST_HID_SERVICE_MIRA ||
		g_hidInst.svc == HSVC_CAST_HID_SERVICE_MIRA2) {
		for (int i = 0; i < g_hidInst.eventList->len; i++) {
			node = hudi_list_at(g_hidInst.eventList, i);
			report = (HidReport *)node->val;
			if (report->type == HCCAST_HID_EVT_FUNCKEY)
				return 0;

			if (report->data[1] == 0x83 || report->data[6] == 0x87) {
				/* lastest pressed hid report node */
				newNodeIndex = i;
			}
		}

		while(g_hidInst.eventList->len) {
			node = hudi_list_lpop(g_hidInst.eventList);
			report = (HidReport *)node->val;
			if (report->data[1] == 0x83 || report->data[6] == 0x87) {
				if (index == newNodeIndex) {
					hudi_list_rpush(g_hidInst.preProcList, node);
				} else {
					CastHidFreeEventListNode(report);
					free(node);
				}
			} else {
				hudi_list_rpush(g_hidInst.preProcList, node);
			}
			index++;
		}

		*deqList = g_hidInst.preProcList;

	}
	return 0;
}


static void *CastHidEventDequeueThread(void *args)
{
	HidReport *report = NULL;
	hudi_list_node_t *node = NULL;
	unsigned char *buf = NULL;
	unsigned short x, y;
	int feed;
	int currentPolicy;
	int interval = g_hidInst.feedInterval;
	struct sched_param newPriority;
	hudi_list_t *deqList = NULL;

	usleep(500*1000);

	while (!g_hidInst.queueStop) {
		pthread_mutex_lock(&g_hidInst.mtx);
		CastHidEventDequeuePreprocess(&deqList);

		if (g_hidInst.eventCallback && deqList && deqList->len > 0) {
			node = hudi_list_lpop(deqList);
			if (node) {
				report = (HidReport *)node->val;
				buf = report->data;
				{
					static uint32_t deq_seq;

					deq_seq++;
#if HSVC_CAST_HID_TP_TRACE_ENABLE
					if (deq_seq <= 15U || (deq_seq % 25U) == 0U) {
						CAST_HID_TP_TRACE_LOG(
							"[HID_TP_TRACE] cast_hid dequeue#%u evt=%u len=%u svc=%d ch=%d "
							"b[0..7]=%02X %02X %02X %02X %02X %02X %02X %02X\n",
							(unsigned)deq_seq, report->type, report->len,
							(int)g_hidInst.svc, (int)g_hidInst.ch,
							(unsigned)(report->len > 0 ? buf[0] : 0),
							(unsigned)(report->len > 1 ? buf[1] : 0),
							(unsigned)(report->len > 2 ? buf[2] : 0),
							(unsigned)(report->len > 3 ? buf[3] : 0),
							(unsigned)(report->len > 4 ? buf[4] : 0),
							(unsigned)(report->len > 5 ? buf[5] : 0),
							(unsigned)(report->len > 6 ? buf[6] : 0),
							(unsigned)(report->len > 7 ? buf[7] : 0));
					}
#endif
				}
				g_hidInst.eventCallback(report->type, report->data, report->len);
#if 0
				printf("hid_msg");
				for (int i = 0; i < report->len; i++) {
					printf(" %02x", (uint8_t)buf[i]);
				}
				printf("\n");
#endif
				CastHidFreeEventListNode(report);
				free(node);
				feed = 1;
			}
		}

		pthread_mutex_unlock(&g_hidInst.mtx);

		if (feed) {
			usleep(interval * 1000);
			feed = 0;
		} else {
			usleep(1000);
		}
	}

	return NULL;
}

int CastHidEventInqueue(unsigned int type, char *data, unsigned int len)
{
	char *buf = NULL;
	HidReport *report = NULL;
	hudi_list_node_t *node = NULL;

	pthread_mutex_lock(&g_hidInst.mtx);

	if (g_hidInst.eventList) {
		buf = (unsigned char *)malloc(len);
		if (!buf) {
			pthread_mutex_unlock(&g_hidInst.mtx);
			return -1;
		}

		report = malloc(sizeof(HidReport));
		if (!report) {
			pthread_mutex_unlock(&g_hidInst.mtx);
			return -1;
		}
		memcpy(buf, data, len);
		report->type = type;
		report->data = buf;
		report->len = len;
		node = hudi_list_node_new(report);
		hudi_list_rpush(g_hidInst.eventList, node);
		{
			static uint32_t inq_seq;

			inq_seq++;
#if HSVC_CAST_HID_TP_TRACE_ENABLE
			if (inq_seq <= 15U || (inq_seq % 25U) == 0U) {
				CAST_HID_TP_TRACE_LOG(
					"[HID_TP_TRACE] cast_hid inqueue#%u evt=%u len=%u qlen=%u svc=%d ch=%d\n",
					(unsigned)inq_seq, type, len,
					(unsigned)g_hidInst.eventList->len,
					(int)g_hidInst.svc, (int)g_hidInst.ch);
			}
#endif
		}
	}

	pthread_mutex_unlock(&g_hidInst.mtx);

	return 0;
}

static bool EventPreprocess(struct input_event *e)
{
	static uint32_t last_tick = 0;
	static uint32_t last_code = 0;
	static bool first_press = 0;
	uint32_t duration = 0;
	uint32_t interval = 0;

	if (e->value != 0 && e->value != 1 && e->type != EV_MSC)
		return false;
	if (e->value == 0 && e->code == 0)
		return false;

	if (e->type == EV_KEY) {
		if (e->value == 1) {
			// pressed
			last_tick = cast_hid_get_tick_ms();
			last_code = e->code;
			first_press = true;
			return true;
		} else if (e->value == 0) {
			// released
			e->code = last_code;
			last_code = 0;
			first_press = false;
			return true;
		}
	} else if (e->type == EV_MSC) {
		// repeat key
		duration = cast_hid_get_tick_ms() - last_tick;
		interval = first_press ? FIRST_REPEAT_INTERVAL : SUBSEQUENT_REPEAT_INTERVAL;
		if (last_code && duration > interval) {
			last_tick = cast_hid_get_tick_ms();
			e->code = last_code;
			e->value = 1;
			first_press = false;
			return true;
		}
	}

	return false;
}

static int Code2FuncKey(struct input_event *e, HsvcCastHidFeedFuncKeyReq *req)
{
	if (e->code == KEY_UP || e->code == KEY_DOWN) {
		req->evt = e->code == KEY_UP ? HSVC_CAST_HID_CONSUMER_ZOOM_IN \
								:HSVC_CAST_HID_CONSUMER_ZOOM_OUT;
		req->status = e->value;
	} else if (e->code == KEY_LEFT || e->code == KEY_RIGHT) {
		req->evt = e->code == KEY_RIGHT ? HSVC_CAST_HID_CONSUMER_ZOOM_IN2 \
								:HSVC_CAST_HID_CONSUMER_ZOOM_OUT2;
		req->status = e->value;
	} else if (e->code == KEY_PAGEUP || e->code == KEY_PREVIOUS) {
		/* HID_CONSUMER_VOL_UP Response take photo in phone */
		req->evt = e->code = HSVC_CAST_HID_CONSUMER_VOL_UP;
		req->status = e->value;
	} else if (e->code == KEY_PAGEDOWN || e->code == KEY_NEXT) {
		req->evt = e->code = HSVC_CAST_HID_CONSUMER_VOL_DOWN;
		req->status = e->value;
	} else if (e->code == KEY_YELLOW) {
		req->evt = HSVC_CAST_HID_CONSUMER_HOME;
		req->status = e->value;
	} else {
		return -1;
	}
	return 0;
}

static bool CastHidBtFuncKeyEnabled(void)
{
	if (!g_hidInst.runningSta)
		return false;

	if (g_hidInst.ch != HSVC_CAST_HID_CHANNEL_BLE &&
	    g_hidInst.ch != HSVC_CAST_HID_CHANNEL_MIRA_UIBC_HID &&
	    g_hidInst.ch != HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC &&
	    g_hidInst.ch != HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC2)
		return false;

	return g_hidInst.svc == HSVC_CAST_HID_SERVICE_AIR ||
	       g_hidInst.svc == HSVC_CAST_HID_SERVICE_MIRA ||
	       g_hidInst.svc == HSVC_CAST_HID_SERVICE_MIRA2;
}

static void CastHidBtNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcBtNotifyTopic *notify = (HsvcBtNotifyTopic *)request->data;
	struct input_event in = {0};
	HsvcCastHidFeedFuncKeyReq keyEvt = {0};

	(void)consumer;
	(void)topic;

	if (notify->notifyType != HSVC_BT_NOTIFY_INPUT_EVENT)
		return;

	if (!CastHidBtFuncKeyEnabled())
		return;

	in.type = notify->inputEvent.type;
	in.code = notify->inputEvent.code;
	in.value = notify->inputEvent.value;

	if (in.type != EV_KEY || (in.value != 0 && in.value != 1))
		return;

	if (Code2FuncKey(&in, &keyEvt) == 0)
		CastHidFeedFuncKey(&keyEvt);
}

static void CastHidSubscribeBtNotifyTopic(void)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = CastHidBtNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &consumer);
}

static int InputPosixSignalInit(void)
{
	int fd = 0;
	int reuseAddr = 1;
	struct sockaddr_in addr;

	fd = socket(AF_INET, SOCK_STREAM, 0);
	if(fd < 0)
	{
		hsvc_log(HSVC_LL_ERROR, "%s Could not socket", __func__);
		return -1;
	}

	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuseAddr, sizeof(reuseAddr));

	addr.sin_family = AF_INET;
	addr.sin_port = htons(INPUT_SIGNAL_PORT);
	addr.sin_addr.s_addr = inet_addr("127.0.0.1");
	if(bind(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0)
	{
		hsvc_log(HSVC_LL_ERROR, "%s Could not bind: %s", __func__, strerror(errno));
		close(fd);
		return -1;
	}

	if(listen(fd, 1) != 0)
	{
		hsvc_log(HSVC_LL_ERROR, "%s Could not listen: %s", __func__, strerror(errno));
		close(fd);
		return -1;
	}

	return fd;
}

static int InputPosixSendSignal(void)
{
	int fd = 0;
	struct sockaddr_in addr;

	fd = socket(AF_INET, SOCK_STREAM, 0);
	if(fd < 0)
	{
		hsvc_log(HSVC_LL_ERROR, "%s Could not socket", __func__);
		return -1;
	}

	addr.sin_family = AF_INET;
	addr.sin_port = htons(INPUT_SIGNAL_PORT);
	addr.sin_addr.s_addr = inet_addr("127.0.0.1");

	if(connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0)
	{
		hsvc_log(HSVC_LL_ERROR, "%s Could not connect: %s\n", __func__, strerror(errno));
		close(fd);
		return -1;
	}

	close(fd);
}

static void *CastHidInputTask(void *arg)
{
	int i;
	int fd;
	int nfd = 0;
	int fds[MAX_INPUT_DEVICES + 1];
	uint8_t path[32];
	struct pollfd *pfd;
	struct input_event in;
	char name[128] = "Unknown";
	HidInputType types[MAX_INPUT_DEVICES + 1];
	HsvcCastHidFeedFuncKeyReq keyEvt = {0};
	HsvcCastHidFeedInputEventReq tpEvt = {0};

	for (i = 0; i < MAX_INPUT_DEVICES; i++) {
		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		fd = open(path, O_RDONLY);
		if (fd < 0)
			continue;

		ioctl(fd, EVIOCGNAME(sizeof(name)), name);
		if (strstr(name, "key")) {
			fds[nfd] = fd;
			types[nfd] = INPUT_TYPE_KEY;
			nfd++;
		} else if (strstr(name, "tp")) {
			fds[nfd] = fd;
			types[nfd] = INPUT_TYPE_TP;
			nfd++;
		} else {
			close(fd);
		}
	}

	hsvc_log(HSVC_LL_NOTICE, "CastHidInputTask(), Input device num: %d\n", nfd);

	if (!nfd)
		return NULL;

	fds[nfd] = InputPosixSignalInit();
	types[nfd] = INPUT_TYPE_USER;
	nfd++;

	pfd = (struct pollfd *)malloc(sizeof(struct pollfd) * nfd);
	memset(pfd, 0, sizeof(struct pollfd) * nfd);

	for (i = 0; i < nfd; i++) {
		pfd[i].fd = fds[i];
		pfd[i].events = POLLIN | POLLRDNORM;
	}

	while (!g_hidInst.inputStop) {
		if (poll(pfd, nfd, -1) <= 0) {
			continue;
		}

		for (i = 0; i < nfd; i++) {
			if (pfd[i].revents == 0)
				continue;

			if (read(fds[i], &in, sizeof(struct input_event)) != sizeof(struct input_event))
				continue;

			if (types[i] == INPUT_TYPE_KEY) {
				if (!EventPreprocess(&in))
					continue;

				if (Code2FuncKey(&in, &keyEvt) == 0)
					CastHidFeedFuncKey(&keyEvt);
			} else if (types[i] == INPUT_TYPE_TP && g_hidInst.touchEnable) {
				tpEvt.type = in.type;
				tpEvt.code = in.code;
				tpEvt.value = in.value;
				CastHidFeedInputEvent(&tpEvt);
			}
		}
	}

	for (i = 0; i < nfd; i++) {
		close(fds[i]);
	}

	free(pfd);
	return 0;
}

static int CastHidInputInit(void)
{
	if (g_hidInst.inputTid) {
		hsvc_log(HSVC_LL_ERROR, "CastHidInputInit() is running\n");
		return -1;
	}

	pthread_attr_t attr;
	pthread_attr_init(&attr);
#ifdef __HCRTOS__
	struct sched_param params = {.sched_priority = 16};
	pthread_attr_setschedparam(&attr, &params);
#endif
	pthread_attr_setstacksize(&attr, 0x2000);
	if(pthread_create(&g_hidInst.inputTid, &attr, CastHidInputTask, NULL) != 0) {
		hsvc_log(HSVC_LL_ERROR, "pthread_create CastHidInputTask error!!!\n");
	}
	pthread_attr_destroy(&attr);
}

static int CastHidInputDelete(void)
{
	if (g_hidInst.inputTid) {
		g_hidInst.inputStop = 1;
		InputPosixSendSignal();
		pthread_join(g_hidInst.inputTid, NULL);
	}
	g_hidInst.inputStop = 0;
	g_hidInst.inputTid = 0;
}

static int CastHidStartService(HsvcCastHidStartServiceReq *req)
{
	pthread_attr_t attr;
	hccast_hid_tp_info_t arg = {0};
	hccast_hid_serv_type_e servType = 0;
	HidDtsInfo *info = &g_hidInst.dtsInfo;
	CastHidEventCallback svcCallback = NULL;
	HsvcCastHidServiceType svc = req->svc;

	arg.tp_width = info->tpWidth;
	arg.tp_height = info->tpHeight;
	arg.tp_h_inv = info->tpHorInvert;
	arg.tp_v_inv = info->tpVertInvert;
	arg.scr_rotate = info->screenRotate / 90;
	svcCallback = req->evtCallback;
	g_hidInst.eventCallback = req->evtCallback;
	g_hidInst.svc = svc;
	g_hidInst.ch  = req->channel;
	g_hidInst.feedInterval = 10;
	/* Dequeue feed time interval, unit: ms*/

	if (svc == HSVC_CAST_HID_SERVICE_AIR || req->channel == HSVC_CAST_HID_CHANNEL_BLE ||
	    req->channel == HSVC_CAST_HID_CHANNEL_MIRA_UIBC_HID ||
	    req->channel == HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC ||
	    req->channel == HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC2) {
		g_hidInst.eventList = hudi_list_new();
		g_hidInst.eventList->free = CastHidFreeEventListNode;
		g_hidInst.preProcList = hudi_list_new();
		g_hidInst.preProcList->free = CastHidFreeEventListNode;
		if (svc == HSVC_CAST_HID_SERVICE_AIR || req->channel == HSVC_CAST_HID_CHANNEL_BLE) {
			svcCallback = CastHidEventInqueue;
		} else if (req->channel == HSVC_CAST_HID_CHANNEL_MIRA_UIBC_HID ||
		           req->channel == HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC ||
		           req->channel == HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC2) {
			g_hidInst.eventCallback = req->evtCallback2;
		}
		pthread_attr_init(&attr);
#ifdef __HCRTOS__
		struct sched_param params = {.sched_priority = 16};
		pthread_attr_setschedparam(&attr, &params);
#endif
		pthread_attr_setstacksize(&attr, 0x1000);
		pthread_create(&g_hidInst.queueTid, &attr, CastHidEventDequeueThread, NULL);
		pthread_attr_destroy(&attr);
	}

	CastHidInputInit();

	if (svc == HSVC_CAST_HID_SERVICE_IUM) {
		servType = HCCAST_HID_SERV_IUM;
		arg.tp_type = HCCAST_HID_TP_MULTI;
	} else if (svc == HSVC_CAST_HID_SERVICE_AUM) {
		servType = HCCAST_HID_SERV_AUM;
		arg.tp_type = HCCAST_HID_TP_MULTI;
	} else if (svc == HSVC_CAST_HID_SERVICE_MIRA) {
		arg.no_convert = 1;
		servType = HCCAST_HID_SERV_MIRA;
		if (req->channel == HSVC_CAST_HID_CHANNEL_BLE) {
			arg.tp_type = HCCAST_HID_TP_MULTI;
		} else if (req->channel == HSVC_CAST_HID_CHANNEL_MIRA_UIBC_HID) {
			arg.tp_type = HCCAST_HID_TP_UIBC;
		} else if (req->channel == HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC) {
			arg.tp_type = HCCAST_HID_TP_GENERIC;
		} else if (req->channel == HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC2) {
			arg.tp_type = HCCAST_HID_TP_GENERIC2;
		}
	} else if (svc == HSVC_CAST_HID_SERVICE_MIRA2) {
		servType = HCCAST_HID_SERV_MIRA2;
		arg.tp_type = HCCAST_HID_TP_MULTI;
	} else if (svc == HSVC_CAST_HID_SERVICE_AIR) {
		servType = HCCAST_HID_SERV_AIR;
		arg.tp_type = HCCAST_HID_TP_MULTI;
	} else if (svc == HSVC_CAST_HID_SERVICE_ICAR) {
		arg.tp_type = HCCAST_HID_TP_ICAR;
	} else if (svc == HSVC_CAST_HID_SERVICE_ACAR) {
		arg.no_convert = 1;
		servType = HCCAST_HID_SERV_MIRA2;
		arg.tp_type = HCCAST_HID_TP_ACAR;
	}
	g_hidInst.devType = arg.tp_type;

	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	hccast_hid_start(servType, svcCallback);
	if (arg.tp_type == HCCAST_HID_TP_ICAR || arg.tp_type == HCCAST_HID_TP_MULTI ||
		arg.tp_type == HCCAST_HID_TP_UIBC || arg.tp_type == HCCAST_HID_TP_GENERIC ||
		arg.tp_type == HCCAST_HID_TP_ACAR || arg.tp_type == HCCAST_HID_TP_GENERIC2) {
		hccast_hid_tp_init(&arg);
	}
	g_hidInst.runningSta = 1;
	hsvc_log(HSVC_LL_NOTICE,
		"%s svc=%d ch=%d devType=%d tp=%ux%u touchEn=%d",
		__func__, (int)svc, (int)req->channel, (int)g_hidInst.devType,
		(unsigned)arg.tp_width, (unsigned)arg.tp_height, (int)g_hidInst.touchEnable);
	return 0;
}

static int CastHidStopService(void)
{
	if (g_hidInst.queueTid) {
		g_hidInst.queueStop = 1;
		pthread_join(g_hidInst.queueTid, NULL);
		g_hidInst.queueTid = 0;
		g_hidInst.queueStop = 0;
	}
		
	if (g_hidInst.eventList) {
		hudi_list_destroy(g_hidInst.eventList);
		g_hidInst.eventList = NULL;
	}

	if (g_hidInst.preProcList) {
		hudi_list_destroy(g_hidInst.preProcList);
		g_hidInst.preProcList = NULL;
	}

	hccast_hid_stop();

	CastHidInputDelete();

	g_hidInst.runningSta = 0;
	g_hidInst.eventCallback = NULL;
	return 0;
}

static int CastHidSetVideoInfo(HsvcCastHidSetVideoInfoReq *req)
{
	hccast_hid_video_info_t info = {0};
	info.w = req->width;
	info.h = req->height;
	info.src_w = req->srcWidth;
	info.src_h = req->srcHeight;
	info.full_screen = req->fullScreen;
	info.cast_type = req->castType;
	info.rotate = req->rotate;
	info.flip = req->flip;
	return hccast_hid_video_info_set(&info);
}

static int CastHidEventProcess(hccast_hid_report_evt_e event, char *data, unsigned int len)
{
	Topic topic = TOPIC_HSVC_CAST_HID_NOTIFY;
	HsvcCastHidNotifyTopic notify = { 0 };
	int ret = 0;

	switch (event) {
	case HCCAST_HID_EVT_TP_INVALID: {
		printf("%s(), line:%d. HCCAST_HID_INVALID_CERT\n", __func__, __LINE__);
		g_hidInst.isTpDemo = true;
		notify.notifyType = HSVC_CAST_HID_NOTIFY_TP_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HCCAST_HID_EVT_TPM_INVALID: {
		printf("%s(), line:%d. HCCAST_HIDM_INVALID_CERT\n", __func__, __LINE__);
		g_hidInst.isTpmDemo = true;
		notify.notifyType = HSVC_CAST_HID_NOTIFY_TPM_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	default:
		break;
	}

	return ret;
}

static void CastHidCloseSession(int32_t sessionId, void *cookie)
{
	CastHidStopService();
}

static int CastHidOpenSession(int sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

	Binder binder = {
		.OnSessionClosed = CastHidCloseSession,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "CastHID");
	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CAST_HID_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	Topic topic = TOPIC_HSVC_CAST_HID_NOTIFY;
	SAMGR_AddTopic(&topic);
	CastHidInstanceInit();
	CastHidSubscribeBtNotifyTopic();
#if defined(CONFIG_HSVC_CAST_HID_SINGLE_TOUCH)
	hccast_hid_init(HCCAST_HID_FEATURE_TOUCH_SINGLE, (hccast_hid_event_cb)CastHidEventProcess, 0, 0);
#elif defined(CONFIG_HSVC_CAST_HID_MULTI_TOUCH)
	hccast_hid_init(HCCAST_HID_FEATURE_TOUCH_MULTI, (hccast_hid_event_cb)CastHidEventProcess, 0, 0);
#else
	hccast_hid_init(HCCAST_HID_FEATURE_KEY_MOUSE, (hccast_hid_event_cb)CastHidEventProcess, 0, 0);
#endif
	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	//hsvc_log(HSVC_LL_NOTICE, "CastHidMessageHandle MsgId : %d \n", msg->msgId);
	switch (msg->msgId) {
	case HSVC_CAST_HID_MSG_OPEN_SESSION: {
		CastHidOpenSession(sessionId);
		Response response = { .data = (void *)NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CAST_HID_MSG_START_SERVICE: {
		HsvcCastHidStartServiceReq *req = (HsvcCastHidStartServiceReq *)msg->data;
		CastHidStartService(req);
		Response response = { .data = (void *)NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		struct sched_param newPriority;
		int currentPolicy;
		pthread_getschedparam(pthread_self(), &currentPolicy, &newPriority);
		newPriority.sched_priority = PRI_ABOVE_NORMAL;
		pthread_setschedparam(pthread_self(), currentPolicy, &newPriority);
		break;
	}
	case HSVC_CAST_HID_MSG_STOP_SERVICE: {
		CastHidStopService();
		Response response = { .data = (void *)NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		struct sched_param newPriority;
		int currentPolicy;
		pthread_getschedparam(pthread_self(), &currentPolicy, &newPriority);
		newPriority.sched_priority = PRI_NORMAL;
		pthread_setschedparam(pthread_self(), currentPolicy, &newPriority);
		break;
	}
	case HSVC_CAST_HID_MSG_FEED_EVENT: {
		HsvcCastHidFeedInputEventReq *req = (HsvcCastHidFeedInputEventReq *)msg->data;
		hsvc_log(HSVC_LL_DEBUG, "HSVC_CAST_HID_MSG_FEED_EVENT");
		CastHidFeedInputEvent(req);
		Response response = { .data = (void *)NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CAST_HID_MSG_SET_VIDEO_INFO: {
		HsvcCastHidSetVideoInfoReq *req = (HsvcCastHidSetVideoInfoReq *)msg->data;
		CastHidSetVideoInfo(req);
		Response response = { .data = (void *)NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CAST_HID_MSG_FEED_FUNC_KEY: {
		HsvcCastHidFeedFuncKeyReq *req = (HsvcCastHidFeedFuncKeyReq *)msg->data;
		CastHidFeedFuncKey(req);
		Response response = { .data = (void *)NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CAST_HID_MSG_SET_TOUCH_ENABLE: {
		g_hidInst.touchEnable = (bool)msg->data;
		hsvc_log(HSVC_LL_NOTICE, "Set cast hid touch enable: %d\n", g_hidInst.touchEnable);
		break;
	}
	case HSVC_CAST_HID_MSG_SET_IGNORE_AREA: {
		HsvcCastHidSetIgnoreAreaReq *req = (HsvcCastHidSetIgnoreAreaReq *)msg->data;
		hccast_hid_ignore_area_t area;
		area.enable = req->enable;
		area.x = req->x;
		area.y = req->y;
		area.w = req->w;
		area.h = req->h;
		hccast_hid_ignore_area_set(&area);
		Response response = { .data = (void *)NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CAST_HID_MSG_IS_TP_DEMO: {
		Response response = { .data = (void *)g_hidInst.isTpDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_CAST_HID_MSG_IS_TPM_DEMO: {
		Response response = { .data = (void *)g_hidInst.isTpmDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	default :
		break;
	}

}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, 15, 0x800, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_castHidService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_castHidService);
	hsvc_log(HSVC_LL_INFO, "Register CAST HID Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
#include <kernel/lib/console.h>
#include <stdlib.h>

#define HID_CMD_FUNCKEY_REPORT_LEN             3
#define HID_CMD_TP_MULTI_REPORT_LEN            11

static unsigned int CastHidCmdReportTypeByLen(unsigned int len)
{
	if (len == HID_CMD_FUNCKEY_REPORT_LEN)
		return HCCAST_HID_EVT_FUNCKEY;

	if (len == HID_CMD_TP_MULTI_REPORT_LEN)
		return HCCAST_HID_EVT_TP_MULTI;

	return 0;
}

static int CastHidSetIgnoreArea(int argc, char *argv[])
{
	if (argc >= 6) {
		hccast_hid_ignore_area_t area;
		area.enable = atoi(argv[1]);
		area.x = atoi(argv[2]);
		area.y = atoi(argv[3]);
		area.w = atoi(argv[4]);
		area.h = atoi(argv[5]);
		hccast_hid_ignore_area_set(&area);
	} else {
		printf("Usage: %s <enable> <x> <y> <w> <h>\n", argv[0]);
	}
	return 0;
}

static void CastHidInqueueUsage(const char *cmd)
{
	printf("Usage: %s <hex byte> [hex byte...]\n", cmd);
	printf("report length: %d funckey, %d tp_multi\n", HID_CMD_FUNCKEY_REPORT_LEN, HID_CMD_TP_MULTI_REPORT_LEN);
	printf("example: %s 00 01 00\n", cmd);
}

static int CastHidParseUnsigned(const char *arg, int base, unsigned long max, unsigned long *value)
{
	char *end = NULL;
	unsigned long v;

	errno = 0;
	v = strtoul(arg, &end, base);
	if (errno || end == arg || *end != '\0' || v > max) {
		return -1;
	}

	*value = v;
	return 0;
}

static int CastHidIsQueueReady(void)
{
	int ready;

	pthread_mutex_lock(&g_hidInst.mtx);
	ready = g_hidInst.eventList != NULL;
	pthread_mutex_unlock(&g_hidInst.mtx);

	return ready;
}

static int CastHidInqueueCmd(int argc, char *argv[])
{
	int ret;
	int len;
	unsigned int type;
	unsigned long byte;
	unsigned char *data = NULL;

	if (argc < 2) {
		CastHidInqueueUsage(argv[0]);
		return -1;
	}

	if (!CastHidIsQueueReady()) {
		printf("HID event queue is not ready, start HID service first\n");
		return -1;
	}

	len = argc - 1;
	type = CastHidCmdReportTypeByLen((unsigned int)len);
	if (!type) {
		printf("Invalid hid report length: %d\n", len);
		CastHidInqueueUsage(argv[0]);
		return -1;
	}

	data = malloc(len);
	if (!data) {
		printf("No memory for hid report\n");
		return -1;
	}

	for (int i = 0; i < len; i++) {
		if (CastHidParseUnsigned(argv[i + 1], 16, 0xff, &byte) < 0) {
			printf("Invalid hid report byte: %s\n", argv[i + 1]);
			CastHidInqueueUsage(argv[0]);
			free(data);
			return -1;
		}
		data[i] = (unsigned char)byte;
	}

	ret = CastHidEventInqueue((unsigned int)type, (char *)data, (unsigned int)len);
	if (ret == 0) {
		// printf("hid_inqueue type=%u len=%d\n", type, len);
	}

	free(data);
	return ret;
}

CONSOLE_CMD(hid, NULL, NULL, CONSOLE_CMD_MODE_SELF, "hid")
CONSOLE_CMD(hid_ignore_area, "hid", CastHidSetIgnoreArea, CONSOLE_CMD_MODE_SELF, "set hid ignore area")
CONSOLE_CMD(hid_inqueue, "hid", CastHidInqueueCmd, CONSOLE_CMD_MODE_SELF, "queue hid report: <hex byte...>")
#endif
