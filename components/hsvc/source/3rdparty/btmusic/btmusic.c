#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __HCRTOS__
#include <log_inner.h>
#endif

#include <pthread.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string.h>
#ifdef __linux__
#include <ctype.h>
#elif defined(__HCRTOS__)
#include <linux/ctype.h>
#include <nuttx/mtd/mtd.h>
#include <sys/mount.h>
#endif

#include <hsvc_btmusic.h>

#define BTMUSIC_UART_INDEX (0)

// FklByteVector
#define FKL_CONTAINER_MALLOC malloc
#define FKL_CONTAINER_CALLOC calloc
#define FKL_CONTAINER_REALLOC realloc
#define FKL_CONTAINER_FREE free
#define FKL_VECTOR_ELM_TYPE uint8_t
#define FKL_VECTOR_ELM_TYPE_NAME Byte
#include "vector.h"

static int g_UartFd = -1;
static pthread_t g_msgThread;
static bool g_msgThreadRunning;

static inline BOOL IsMsgHead(uint8_t byte)
{
	switch (byte) {
	case 0xAA:
	case 0xCC:
	case 0xDD:
	case 0xEE:
	case 0xFF:
		return 1;
	}
	return 0;
}

typedef struct {
	FklByteVector *msgBuf;
	BOOL has_next;
	uint8_t next_head;
} ReadMsgArg;

static inline int ReadMsgHead(ReadMsgArg *arg)
{
	assert(g_UartFd >= 0);

	FklByteVector *msgBuf = arg->msgBuf;
	if (arg->has_next) {
		fklByteVectorPushBack2(msgBuf, arg->next_head);
		arg->has_next = 0;
		if (IsMsgHead(arg->next_head)) {
			return 0;
		} else {
			return -1;
		}
	}

	uint8_t byte = 0;
	if (read(g_UartFd, &byte, 1)) {
		fklByteVectorPushBack2(msgBuf, byte);
		if (IsMsgHead(byte)) {
			return 0;
		} else {
			return -1;
		}
	}
	return -1;
}

static inline int DoReadActionMsg(ReadMsgArg *arg)
{
	FklByteVector *buf = arg->msgBuf;
	uint8_t action_type = 0;
	uint8_t msg_end = 0;

	if (read(g_UartFd, &action_type, 1) == 0)
		return -1;
	fklByteVectorPushBack2(buf, action_type);

	if (read(g_UartFd, &msg_end, 1) == 0)
		return -1;
	fklByteVectorPushBack2(buf, msg_end);

	if (msg_end == 0x55) {
		return 0;
	} else {
		--buf->size;
		arg->has_next = 1;
		arg->next_head = msg_end;
		return -1;
	}

	return -1;
}

static inline int DoReadBatteryMsg(ReadMsgArg *arg)
{
	FklByteVector *buf = arg->msgBuf;
	uint8_t battery_value[2] = { 0 };
	uint8_t msg_end = 0;

	ssize_t battery_value_len = read(g_UartFd, &battery_value[0], sizeof(battery_value));
	if (battery_value_len < 0)
		return -1;
	for (ssize_t i = 0; i < battery_value_len; ++i) {
		fklByteVectorPushBack2(buf, battery_value[i]);
	}

	if (battery_value_len < sizeof(battery_value))
		return -1;

	if (read(g_UartFd, &msg_end, 1) == 0)
		return -1;
	fklByteVectorPushBack2(buf, msg_end);

	if (msg_end == 0x66) {
		return 0;
	} else {
		--buf->size;
		arg->has_next = 1;
		arg->next_head = msg_end;
		return -1;
	}
	return -1;
}

static inline int DoReadDateMsg(ReadMsgArg *arg)
{
	FklByteVector *buf = arg->msgBuf;
	uint8_t date_value[6] = { 0 };
	uint8_t msg_end = 0;

	ssize_t date_value_len = read(g_UartFd, &date_value[0], sizeof(date_value));
	if (date_value_len < 0)
		return -1;
	for (ssize_t i = 0; i < date_value_len; ++i) {
		fklByteVectorPushBack2(buf, date_value[i]);
	}

	if (date_value_len < sizeof(date_value))
		return -1;

	if (read(g_UartFd, &msg_end, 1) == 0)
		return -1;
	fklByteVectorPushBack2(buf, msg_end);

	if (msg_end == 0x66) {
		return 0;
	} else {
		--buf->size;
		arg->has_next = 1;
		arg->next_head = msg_end;
		return -1;
	}
	return -1;
}

static inline int DoReadVariableLengthMsg(ReadMsgArg *arg, uint8_t const end_byte)
{
	uint8_t next_byte = 0;
	for (;;) {
		if (read(g_UartFd, &next_byte, 1)) {
			fklByteVectorPushBack2(arg->msgBuf, next_byte);
			// 读到消息的结尾
			if (next_byte == end_byte) {
				// 尝试读下一个字符
				if (read(g_UartFd, &next_byte, 1)) {
					// 判断是不是消息头
					if (IsMsgHead(next_byte)) {
						// 将消息头储存在arg参数中
						// 下一次读取不用读取消息头
						arg->has_next = 1;
						arg->next_head = next_byte;
						break;
					} else {
						// 说明只是一个普通字符
						fklByteVectorPushBack2(arg->msgBuf, next_byte);
					}
				} else {
					// 读不到字符说明该消息已结束
					break;
				}
			}
		} else {
			// 没有消息结尾
			if (*fklByteVectorBackNonNull(arg->msgBuf) != end_byte) {
				return -1;
			}
			break;
		}
	}
	return 0;
}

static inline int ReadMsg(ReadMsgArg *arg)
{
#warning INCOMPLETE
	FklByteVector *msgBuf = arg->msgBuf;
	if (ReadMsgHead(arg) < 0)
		return -1;
	switch (msgBuf->base[0]) {
	case 0xAA:
		if (DoReadActionMsg(arg) < 0)
			return -1;
		break;
	case 0xCC:
		if (DoReadVariableLengthMsg(arg, 0x66) < 0)
			return -1;
		break;
	case 0xDD:
		if (DoReadDateMsg(arg) < 0)
			return -1;
		break;
	case 0xEE:
		if (DoReadBatteryMsg(arg) < 0)
			return -1;
		break;
	case 0xFF:
		if (DoReadVariableLengthMsg(arg, 0x66) < 0)
			return -1;
		break;
	}
	return 0;
}

static inline void DoActionMsg(const FklByteVector *msgBuf)
{
	static const uint8_t OnPowerOnMsg[3] = { 0xBB, 0x01, 0x55 };
	static const uint8_t OnPowerOffMsg[3] = { 0xBB, 0x02, 0x55 };

	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	HsvcBtMusicNotifyTopic notify = { 0 };
	uint8_t action_type = msgBuf->base[1];
	switch (action_type) {
	case 0x01:
		// power on
		if (write(g_UartFd, OnPowerOnMsg, sizeof(OnPowerOnMsg)) < 0) {
			printf("[WARNING] failed to write power-on message\r\n");
			return;
		}
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_POWER_ON;
		break;
	case 0x02:
		// power off
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_POWER_OFF;
		break;
	case 0x09:
		// play
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_PLAY;
		break;
	case 0x0A:
		// pause
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_PAUSE;
		break;
	case 0x03:
		// charging
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_CHARGING;
		break;
	case 0x04:
		// uncharging
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_UNCHARGING;
		break;
	case 0x05:
		// switch to bluetooth mode
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_SWITCH_TO_BLUETOOTH_MODE;
		break;
	case 0x06:
		// switch to white noise mode
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_SWITCH_TO_WHITE_NOISE_MODE;
		break;
	case 0x07:
		// bluetooth paired
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_BLUETOOTH_PAIRED;
		break;
	case 0x08:
		// bluetooth connected
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_BLUETOOTH_CONNECTED;
		break;
	case 0x0B:
		// play prev
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_BLUETOOTH_PLAY_PREV;
		break;
	case 0x0C:
		// play next
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_BLUETOOTH_PLAY_NEXT;
		break;
	case 0x0D:
		// timer start
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_TIMER_START;
		break;
	case 0x0E:
		// timer stop
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_TIMER_STOP;
		break;

	case 0x1E:
	case 0x3C:
	case 0x5A:
	case 0x78:
	case 0x00:
		// set timer
		notify.notifyType = HSVC_BTMUSIC_NOTIFY_SET_TIMER;
		notify.time = action_type;
		break;

	default:
		printf("[WARNING] invalid action: %d\r\n", action_type);
		return;
		break;
	}

	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static inline void DoDateMsg(const FklByteVector *msgBuf)
{
	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	HsvcBtMusicNotifyTopic notify = { 0 };

	notify.notifyType = HSVC_BTMUSIC_NOTIFY_SET_DATE;
	memcpy(notify.date, &msgBuf->base[1], sizeof(notify.date));
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static inline void DoBatteryMsg(const FklByteVector *msgBuf)
{
	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	HsvcBtMusicNotifyTopic notify = { 0 };

	notify.notifyType = HSVC_BTMUSIC_NOTIFY_SET_BATTERY;
	notify.battery = (msgBuf->base[1] << CHAR_BIT) + msgBuf->base[2];
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static inline void DoCaptionMsg(const FklByteVector *msgBuf)
{
	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	uint32_t len = msgBuf->size - 2;
	HsvcBtMusicNotifyTopic *notify = malloc(sizeof(*notify) + len);
	notify->notifyType = HSVC_BTMUSIC_NOTIFY_CAPTION;
	notify->msg_len = len;
	memcpy(notify->msg, &msgBuf->base[1], len);
	notify->msg[len] = '\0';

	SAMGR_PublishDirect(&topic, (uint8_t *)notify, sizeof(*notify) + len);
}

static inline void DoFileNameMsg(const FklByteVector *msgBuf)
{
	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	uint32_t len = msgBuf->size - 2;
	HsvcBtMusicNotifyTopic *notify = malloc(sizeof(*notify) + len);
	notify->notifyType = HSVC_BTMUSIC_NOTIFY_FILENAME;
	notify->msg_len = len;
	memcpy(notify->msg, &msgBuf->base[1], len);
	notify->msg[len] = '\0';
	printf("[Debug] recv filename: %s, len: %d\n", notify->msg, len);
	SAMGR_PublishDirect(&topic, (uint8_t *)notify, sizeof(*notify) + len);
}

static inline void PublishMsg(const FklByteVector *msgBuf)
{
	uint8_t msg_type = msgBuf->base[0];
	switch (msg_type) {
	case 0xAA:
		DoActionMsg(msgBuf);
		break;
	case 0xCC:
		DoCaptionMsg(msgBuf);
		break;
	case 0xDD:
		DoDateMsg(msgBuf);
		break;
	case 0xEE:
		DoBatteryMsg(msgBuf);
		break;
	case 0xFF:
		DoFileNameMsg(msgBuf);
		break;
	default:
		printf("[%s: %d] unreachable!\r\n", __FILE__, __LINE__);
		abort();
		break;
	}
}

static void *BtMusicMsgProc(void *thread_arg)
{
#warning INCOMPLETE
	FklByteVector msgBuf;

	fklByteVectorInit(&msgBuf, 256 * 1024);

	ReadMsgArg arg = {
		.msgBuf = &msgBuf,
	};

	while (g_msgThreadRunning) {
		if (ReadMsg(&arg) < 0) {
			printf("[WARNING] read invalid message: ");

			uint8_t *cur = msgBuf.base;
			uint8_t *const byte_end = cur + msgBuf.size;
			for (uint8_t *cur = msgBuf.base; cur < byte_end; ++cur) {
				printf("%x ", *cur);
			}
			printf("\r\n");

		} else {
			PublishMsg(&msgBuf);
		}

		msgBuf.size = 0;
	}
	printf("[Exit BtMusicMsgProc]\r\n");

	fklByteVectorUninit(&msgBuf);

	return NULL;
}

static const char *GetName(Service *service)
{
	(void *)service;
	return HSVC_BTMUSIC_SERVICE;
}

static inline int InitMsgProc()
{
	if (g_UartFd < 0)
		return -EFAULT;
	g_msgThreadRunning = 1;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	if (pthread_create(&g_msgThread, &attr, BtMusicMsgProc, NULL)) {
		pthread_attr_destroy(&attr);
		return -EFAULT;
	}
	pthread_attr_destroy(&attr);
	return 0;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	char path[32] = { 0 };
	sprintf(path, "/dev/uart%d", BTMUSIC_UART_INDEX);
	int fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("can't open %s\n", path);
		return FALSE;
	}
	g_UartFd = fd;

	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	SAMGR_AddTopic(&topic);

	InitMsgProc();

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
	(void)service;
	return config;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	static const uint8_t OnPowerOffMsg[3] = { 0xBB, 0x02, 0x55 };
	int32_t sessionId = (int32_t)msg->msgValue;

	int ret = 0;
	Response response = { .len = 0 };

	(void)service;
	switch (msg->msgId) {
	case HSVC_BTMUSIC_MSG_POWER_OFF:
		if (write(g_UartFd, OnPowerOffMsg, sizeof(OnPowerOffMsg)) < 0) {
			printf("[WARNING] failed to write power-off message\r\n");
			return FALSE;
		}
		break;
	default:
		ret = -1;
		goto send_ret;
		break;
	}

	return TRUE;

send_ret:
	response.data = (void *)ret;
	SAMGR_SendResponse(msg, &response);
	return TRUE;
}

static Service g_btmusicService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_btmusicService);
#if defined(_WIN32) || defined(__linux__)
	printf("Register BtMusic Service\n");
#else
	hsvc_log(HSVC_LL_INFO, "Register BtMusic Service");
#endif
}

SYSEX_SERVICE_INIT(Init);

#if 1
#include <kernel/lib/console.h>

static int simple_publish(HsvcBtMusicNotifyType type)
{
	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	HsvcBtMusicNotifyTopic notify = { 0 };
	notify.notifyType = type;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int power_on_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_POWER_ON);
}

static int power_off_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_POWER_OFF);
}

static int play_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_PLAY);
}

static int settimer_test(int argc, char *argv[])
{
	HsvcBtMusicNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_BTMUSIC_NOTIFY_SET_TIMER;
	if (argc == 2)
		notify.time = strtoull(argv[1], NULL, 0);
	else
		notify.time = 30;
	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int setdate_test(int argc, char *argv[])
{
	HsvcBtMusicNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_BTMUSIC_NOTIFY_SET_DATE;
	notify.date[0] = (uint8_t)20;
	notify.date[1] = (uint8_t)1;
	notify.date[2] = (uint8_t)1;
	notify.date[3] = (uint8_t)4;
	notify.date[4] = (uint8_t)17;
	notify.date[5] = (uint8_t)50;
	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int charging_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_CHARGING);
}

static int uncharging_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_UNCHARGING);
}

static int switch_bt_mode_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_SWITCH_TO_BLUETOOTH_MODE);
}

static int switch_white_noise_mode_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_SWITCH_TO_WHITE_NOISE_MODE);
}

static int bt_paired_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_BLUETOOTH_PAIRED);
}

static int bt_connected_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_BLUETOOTH_CONNECTED);
}

static int play_prev_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_BLUETOOTH_PLAY_PREV);
}

static int play_next_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_BLUETOOTH_PLAY_NEXT);
}

static int timer_start_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_TIMER_START);
}

static int timer_stop_test(int argc, char *argv[])
{
	return simple_publish(HSVC_BTMUSIC_NOTIFY_TIMER_STOP);
}

static int set_battery_test(int argc, char *argv[])
{
	HsvcBtMusicNotifyTopic notify = { 0 };
	notify.notifyType = HSVC_BTMUSIC_NOTIFY_SET_BATTERY;
	if (argc == 2)
		notify.battery = strtoull(argv[1], NULL, 0);
	else
		notify.battery = 7400;
	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int caption_test(int argc, char *argv[])
{
	size_t size = argc == 2 ? strlen(argv[1]) : 512;
	HsvcBtMusicNotifyTopic *notify = malloc(sizeof(HsvcBtMusicNotifyTopic) + size);
	notify->notifyType = HSVC_BTMUSIC_NOTIFY_CAPTION;
	if (argc == 2) {
		strncpy(notify->msg, argv[1], size);
		notify->msg[size] = '\0';
		notify->msg_len = size + 1;
	} else {
		strncpy(notify->msg, "Caption test", size - 1);
		notify->msg_len = 13;
	}
	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	SAMGR_Publish(&topic, (uint8_t *)notify, sizeof(HsvcBtMusicNotifyTopic) + size);
}

static int filename_test(int argc, char *argv[])
{
	size_t size = argc == 2 ? strlen(argv[1]) : 256;
	HsvcBtMusicNotifyTopic *notify = malloc(sizeof(HsvcBtMusicNotifyTopic) + size); 
	notify->notifyType = HSVC_BTMUSIC_NOTIFY_FILENAME;
	if (argc == 2) {
		strncpy(notify->msg, argv[1], size);
		notify->msg[size] = '\0';
		notify->msg_len = size + 1;
	} else {
		strcpy(notify->msg, "\xe4\xb8\x80\xe7\x94\x9f\xe7\x88\xb1\xe4\xbd\xa0\xe5\x8d\x83\xe7\x99\xbe\xe5\x9b\x9e\x2d\xe6\xa2\x85\xe8\x89\xb3\xe8\x8a\xb3");
		notify->msg_len = 32;
	}
	Topic topic = TOPIC_HSVC_3RD_BTMUSIC_NOTIFY;
	SAMGR_Publish(&topic, (uint8_t *)notify, sizeof(HsvcBtMusicNotifyTopic) + size);
}

CONSOLE_CMD(btmusic, NULL, NULL, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(poweron, "btmusic", power_on_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(poweroff, "btmusic", power_off_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(play, "btmusic", play_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(settimer, "btmusic", settimer_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(setdate, "btmusic", setdate_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(charging, "btmusic", charging_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(uncharging, "btmusic", uncharging_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(switchbtmode, "btmusic", switch_bt_mode_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(switchwhitenoisemode, "btmusic", switch_white_noise_mode_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(btpaired, "btmusic", bt_paired_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(btconnected, "btmusic", bt_connected_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(playprev, "btmusic", play_prev_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(playnext, "btmusic", play_next_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(timerstart, "btmusic", timer_start_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(timerstop, "btmusic", timer_stop_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(battery, "btmusic", set_battery_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(caption, "btmusic", caption_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")
CONSOLE_CMD(filename, "btmusic", filename_test, CONSOLE_CMD_MODE_SELF, "btmusic test entry")

#endif
