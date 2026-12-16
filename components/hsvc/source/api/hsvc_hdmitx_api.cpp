#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_hdmitx_api.hpp"

namespace HSVC
{

HdmiTxApi::HdmiTxApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_HDMITX_SERVICE, NULL);
}

int HdmiTxApi::SetTvMode(HsvcHdmiTxTvMode tvMode)
{
	return SimpleRequest(HSVC_HDMITX_MSG_SET_TV_MODE, (void*)tvMode, 0);
}

}

#if 0//test code

#include <unistd.h>
#include <kernel/lib/console.h>

static void tv_sys_set(int app_type)
{
	HSVC::HdmiTxApi hdmitx;

	int ret = hdmitx.SetTvMode((HsvcHdmiTxTvMode)app_type);
	printf("%s(), line:%d, ret=%d\n", __func__, __LINE__, ret);
}


static int tv_set_test(int argc, char *argv[])
{
    int opt;
    opterr = 0;
    optind = 0;

	while ((opt = getopt(argc, &argv[0], "s:l")) != EOF) {
		switch (opt) {
		case 's': {
			int tv_type = atoi(optarg);
			printf("set tv type:%d\n", tv_type);
			tv_sys_set(tv_type);
			break;
		}
		default:
			break;
		}
	}

	return 0;
}

CONSOLE_CMD(tv_test, NULL, NULL, CONSOLE_CMD_MODE_SELF, "tv system test")

CONSOLE_CMD(tv_set, "tv_test", tv_set_test, CONSOLE_CMD_MODE_SELF, "Set TV sys\n\t\t\t"
	"tv_set -s [app_tv_type]\n\t\t\t"
	"     [app_tv_type]: 0, auto; 1, 480P; 2, 576P; 3, 720P; 4, 2K; 5, 4K\n\t\t\t"
	)

#endif

