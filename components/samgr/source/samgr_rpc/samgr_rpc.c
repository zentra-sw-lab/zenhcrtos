#include "samgr_rpc_internal.h"

static void InitCommunicationPort(void)
{
	static int initialized;
	int started = 0;

	if (initialized)
		return;

	SamgrRpcSetRunning(1);

#if defined(SAMGR_RPC_USB)
	started |= SamgrRpcInitUsbBackend();
#endif

#if defined(SAMGR_RPC_SOCKET)
	started |= SamgrRpcInitSocketBackend();
#endif

#if defined(SAMGR_RPC_UART)
	started |= SamgrRpcInitUartBackend();
#endif

	if (started == 0) {
		SamgrRpcSetRunning(0);
		return;
	}

	initialized = 1;
}

APP_SERVICE_INIT(InitCommunicationPort);
