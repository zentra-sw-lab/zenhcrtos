#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_uart_api.hpp"

namespace HSVC
{
UartApi::UartApi(void)
{
	id = HSVC_UART_ID_NONE;
	mIdentity = SAMGR_GetIdentity(HSVC_UART_SERVICE, NULL);
}

UartApi::UartApi(HsvcUartId index)
{
	id = index;
	mIdentity = SAMGR_GetIdentity(HSVC_UART_SERVICE, NULL);
}

int UartApi::Open(HsvcUartId index)
{
	id = index;
	return SimpleRequest(HSVC_UART_MSG_OPEN, (void *)id, 0);
}

int UartApi::Open(void)
{
	return SimpleRequest(HSVC_UART_MSG_OPEN, (void *)id, 0);
}

int UartApi::Close(void)
{
	if (id == HSVC_UART_ID_NONE)
		return - 1;

	return SimpleRequest(HSVC_UART_MSG_CLOSE, (void *)id, 0);
}

int UartApi::Write(char *buf, int len)
{
	if (id  == HSVC_UART_ID_NONE)
		return - 1;

	HsvcUartReq *req = (HsvcUartReq *)::malloc(sizeof(HsvcUartReq) + sizeof(char)*len);
	if (!req)
		return -ENOMEM;

	::memset(req, 0, sizeof(HsvcUartReq));

	req->id = id; 
	req->len = len;
	memcpy(req->buf, buf, len);
	
	return SimpleRequest(HSVC_UART_MSG_WRITE, req, sizeof(*req));
}

int UartApi::Read(char *buf, int len)
{
	return SimpleRequest(HSVC_UART_MSG_READ);
}

}

#if 0
static int write_test(int argc, char **argv)
{
	HSVC::UartApi *uart = new HSVC::UartApi(HSVC_UART_ID_2);

	char *buf = "hello world\n";
	char *buf2 = "write test\n";
	uart->Open();
	uart->Write(buf, strlen(buf));
	uart->Write(buf2, strlen(buf2));
	uart->Close();
	return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(uart_test, NULL, NULL, CONSOLE_CMD_MODE_SELF, "hsvc uart test")
CONSOLE_CMD(write_test, "uart_test", write_test, CONSOLE_CMD_MODE_SELF, "write test")
#endif
