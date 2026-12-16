#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_i2c_api.hpp"

namespace HSVC
{
I2cApi::I2cApi(void)
{
	id = HSVC_I2C_ID_NONE;
	mIdentity = SAMGR_GetIdentity(HSVC_I2C_SERVICE, NULL);
}

I2cApi::I2cApi(HsvcI2cId index)
{
	id = index;
	mIdentity = SAMGR_GetIdentity(HSVC_I2C_SERVICE, NULL);
}

int I2cApi::Open(void) 
{
	SimpleRequest(HSVC_I2C_MSG_OPEN, (void *)id, 0);
	return 0;
}

int I2cApi::Open(HsvcI2cId index)
{
	id = index;
	SimpleRequest(HSVC_I2C_MSG_OPEN, (void *)id, 0);
	return 0;
}

int I2cApi::Close(void)
{
	SimpleRequest(HSVC_I2C_MSG_CLOSE, (void *)id, 0);
	return 0;
}

struct TransferCallbackResult : CallbackResult {
	uint8_t *read_buffer;
	int rlen;
	TransferCallbackResult(uint8_t* read_buffer, int rlen, int ret = -1)
		: read_buffer(read_buffer)
		, rlen(rlen)
		, CallbackResult(ret) {}
};

int I2cApi::Transfer(I2cTransferData &data)
{
	uint8_t *wbuffer = NULL, *rbuffer = NULL, rlen = 0;
	int i, len = 0;

	if (id == HSVC_I2C_ID_NONE)
		return -1;

	for (i = 0; i < data.msgc; i++) 
		if (data.msgv[i].flags == 0)
			len += data.msgv[i].length;

	HsvcI2cReq *req = (HsvcI2cReq *)::malloc(sizeof(HsvcI2cReq) + sizeof(uint8_t)*len);

	req->id = id;
	req->msgc = data.msgc;

	wbuffer = req->buffer;

	for (i = 0; i < data.msgc; i++) {
		req->msgv[i].addr = data.msgv[i].addr;
		req->msgv[i].flags = data.msgv[i].flags;
		req->msgv[i].length = data.msgv[i].length;
		if (data.msgv[i].flags == 0) {
			memcpy(wbuffer, data.msgv[i].buffer, data.msgv[i].length);
			wbuffer += data.msgv[i].length;
		} else {
			rbuffer = data.msgv[i].buffer;
			rlen = data.msgv[i].length;
		}
	}

	TransferCallbackResult result(rbuffer, rlen);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<TransferCallbackResult *>((void *)request->opaque);
		HsvcI2cTransferResp *resp = (HsvcI2cTransferResp *)response->data;
		if(resp) {
			r->ret = 0;
			memcpy(r->read_buffer, resp->HsvcI2cReadData, r->rlen);
		}
	};

	return SimpleRequest(HSVC_I2C_MSG_TRANSFER, handler, result, req, sizeof(*req));
}
}

#if 0
static int I2CTest(int argc, char **argv)
{
	HSVC::I2cApi *i2c = new HSVC::I2cApi(HSVC_I2C_ID_2);

	i2c->Open();

	HSVC::I2cApi::I2cTransferData data;

	uint8_t buf[1] = {0};
	uint8_t buf2[16] = {0};
	uint8_t buf3[32] = {0};

	for (int i = 0; i < 32; i++)
		buf3[i] = i;

	data.msgc = 1;
	data.msgv[0].addr = 0x50;
	data.msgv[0].buffer = buf3;
	data.msgv[0].flags = 0;
	data.msgv[0].length = 8;
	i2c->Transfer(data);

	data.msgc = 2;
	data.msgv[0].addr = 0x50;
	data.msgv[0].buffer = buf;
	data.msgv[0].flags = 0;
	data.msgv[0].length = 1;
	data.msgv[1].addr = 0x50;
	data.msgv[1].buffer = buf2;
	data.msgv[1].flags = 1;
	data.msgv[1].length = 8;

	i2c->Transfer(data);

	for (int i = 0; i < 8; i++) {
		printf("%x\n", buf2[i]);
	}

	i2c->Close();

	return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(i2c_test, NULL, NULL, CONSOLE_CMD_MODE_SELF, "hsvc i2c test")
CONSOLE_CMD(wr_test, "i2c_test", I2CTest, CONSOLE_CMD_MODE_SELF, "i2c open")
#endif
