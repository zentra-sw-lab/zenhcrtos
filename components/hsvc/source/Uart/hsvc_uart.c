#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string.h>
#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#include <nuttx/mtd/mtd.h>
#include <sys/mount.h>
#endif
#include <log_inner.h>

#include <hsvc_uart.h>

static int fd_group[4] = { -1, -1, -1, -1 };
static int fd_refs[4] = { 0 };

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_UART_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	//g_displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	//g_propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);

	//Topic topic = TOPIC_HSVC_CVBSRX_NOTIFY;
	//SAMGR_AddTopic(&topic);

	return TRUE;
}

static int HsvcUartOpen(int id)
{
	int index = id - 1;
	int fd;
	char path[32] = {0};

	if (id == HSVC_UART_ID_NONE)
		return -1;

	if (fd_group[index] >= 0) {
		fd_refs[index]++;
		return 0;
	}

	sprintf(path, "/dev/uart%d", index);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("can't open %s\n", path);
		return -2;
	}

	fd_group[index] = fd;
	fd_refs[index]++;

	return 0;
}

static int HsvcUartClose(int id)
{
	int index = id - 1;

	if (id == HSVC_UART_ID_NONE || fd_group[index]  == -1)
		return -1;

	if (fd_refs[index] > 0)
		fd_refs[index]--;
	else
		return -2;
	
	if (fd_refs[index] == 0) {
		close(fd_group[index]);
		fd_group[index] = -1;
	}

	return 0;
}

static int HsvcUartWrite(int id, char *buf, char len)
{
	int index = id - 1;

	if (id == HSVC_UART_ID_NONE || fd_group[index]  == -1)
		return -1;

	write(fd_group[index], buf, len);

	return 0;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	switch (msg->msgId) {
	case HSVC_UART_MSG_OPEN: {
		int ret = HsvcUartOpen((int)msg->data);
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_UART_MSG_CLOSE: {
		int ret = HsvcUartClose((int)msg->data);
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_UART_MSG_WRITE: {
		HsvcUartReq *req = (HsvcUartReq *)msg->data;
		int ret = HsvcUartWrite(req->id, req->buf, req->len);
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_UART_MSG_READ:
		printf("uart read app test\n");
		break;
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

static Service g_uartService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_uartService);
	hsvc_log(HSVC_LL_INFO, "Register Uart Service");
}

SYSEX_SERVICE_INIT(Init);
