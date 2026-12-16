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

#include <hsvc_i2c.h>

#include <nuttx/i2c/i2c_master.h>

static int fd_group[4] = { -1, -1, -1, -1 };
static int fd_refs[4] = { 0 };

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_I2C_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	return true;
}

static int HsvcI2cOpen(int id)
{
	int index = id - 1;
	int fd;
	char path[32] = {0};

	if (id == HSVC_I2C_ID_NONE)
		return -1;

	if (fd_group[index] >= 0) {
		fd_refs[index]++;
		return 0;
	} 

	sprintf(path, "/dev/i2c%d", index);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("can't open %s\n", path);
		return -2;
	}

	fd_group[index] = fd;
	fd_refs[index]++;

	return 0;
}

static int HsvcI2cClose(int id)
{
	int index = id - 1;

	if (id == HSVC_I2C_ID_NONE || fd_group[index] == -1)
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

static HsvcI2cTransferResp *HsvcI2cTransfer(HsvcI2cReq *req, int *rlen)
{
	int i, index = req->id - 1;
	struct i2c_transfer_s xfer;
	struct i2c_msg_s msg[3] = { 0 };
	HsvcI2cTransferResp *resp = NULL;
	char *buffer = (uint8_t *)req->buffer;
	xfer.msgc = req->msgc;

	if (req->id == HSVC_I2C_ID_NONE || fd_group[index]  == -1)
		return NULL;

	for (i = 0; i < xfer.msgc; i++) {
		msg[i].addr	= req->msgv[i].addr;
		msg[i].flags	= req->msgv[i].flags;
		msg[i].length	= req->msgv[i].length;
		
		if (msg[i].flags == 0) {
			msg[i].buffer = buffer;
			buffer += req->msgv[i].length;
		} else {
			resp = (HsvcI2cTransferResp *)malloc(sizeof(*resp) + msg[i].length);
			memset(resp, 0, sizeof(*resp) + msg[i].length);
			msg[i].buffer = resp->HsvcI2cReadData;
			rlen = msg[i].buffer;
		}
	}

	xfer.msgv = msg;

	ioctl(fd_group[index], I2CIOC_TRANSFER, &xfer);
	return  resp;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	switch (msg->msgId) {
	case HSVC_I2C_MSG_OPEN: {
		int ret = HsvcI2cOpen((int)msg->data);
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break; 
	}
	case HSVC_I2C_MSG_CLOSE: {
		int ret = HsvcI2cClose((int)msg->data);
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_I2C_MSG_TRANSFER: {
		int rlen = 0;
		HsvcI2cTransferResp *resp = HsvcI2cTransfer((HsvcI2cReq *)msg->data, &rlen);
		Response response = { .data = (void*)resp, .len = rlen, };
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

static Service g_i2cService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_i2cService);
	hsvc_log(HSVC_LL_INFO, "Register I2C Service");
}

SYSEX_SERVICE_INIT(Init);
