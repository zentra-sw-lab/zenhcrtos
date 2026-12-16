/*hsvc_hdmirx_cec.c*/
#include <hudi/hudi_cec.h>

typedef struct {
	int logicalAddr[HUDI_CEC_DEVICE_BROADCAST];
	int count;
} HdmiCecDevRes;

typedef struct
{
	int exit;
	hudi_handle handle;
	int activeAddr;
	pthread_t threadId;
	pthread_mutex_t mutex;
	pthread_cond_t exitCond;
	int condFlag;

	HdmiCecDevRes deviceRes;
	bool boardcastOn;
	bool isActive;
	bool isStarting;
} HdmiCecInfo;

#define	HDMI_RX_IS_PLUGIN() ( g_hdmiRxStatus.plugIn )
#define	CEC_DEV_IS_BOARDCAST() (g_hdmiCecInfo && g_hdmiCecInfo->boardcastOn)
#define	CEC_DEV_IS_ACTIVE() (g_hdmiCecInfo && g_hdmiCecInfo->isActive)
#define	CEC_DEV_BOARDCAST_SET(set) { if (g_hdmiCecInfo) g_hdmiCecInfo->boardcastOn = set; }
#define	CEC_DEV_ACTIVE_SET(set) { if (g_hdmiCecInfo) g_hdmiCecInfo->isActive = set; }
#define	CEC_EXIT_SET(set) { if (g_hdmiCecInfo) g_hdmiCecInfo->exit = set; }
#define	CEC_EXIT_GET() ( g_hdmiCecInfo->exit )

HdmiCecInfo *g_hdmiCecInfo = NULL;

static int HdmiCecStart(void);
static int HdmiCecStop(void);

static void EnterStandby(void)
{
	Identity id = INVALID_IDENTITY;
	Request request = { .msgId = HSVC_SYSMGR_MSG_STANDBY };

	id = SAMGR_GetIdentity(HSVC_SYSMGR_SERVICE, NULL);
	SAMGR_SendRequest((const Identity*)&id, &request, NULL);
}

static int HdmiCecReportPowerStatus(hudi_cec_la_e addr)
{
	hudi_cec_datapacket_t params = {0};
	return hudi_cec_send_special_command(g_hdmiCecInfo->handle, addr, HUDI_CEC_OPCODE_REPORT_POWER_STATUS, &params);
}

static int HdmiCecReportFeatureAbort(hudi_cec_la_e addr)
{
	hudi_cec_datapacket_t params = {0};
	return hudi_cec_send_special_command(g_hdmiCecInfo->handle, addr, HUDI_CEC_OPCODE_FEATURE_ABORT, &params);
}

static void *HdmiCecMsgTask(void *args)
{
	if (!args)
		return NULL;

	hsvc_log(HSVC_LL_NOTICE, "%s enter", __func__);

	HdmiCecInfo *CecInfo = (HdmiCecInfo*) args;

	hudi_cec_cmd_t cmd = { 0, };

	uint32_t checkCount = 0;
	while (!CEC_EXIT_GET()) {
		if (hudi_cec_msg_receive(CecInfo->handle, &cmd, true) == 0) {
			hsvc_log(HSVC_LL_NOTICE, "\t[MSG in]: 0x%02x 0x%02x 0x%02x 0x%02x 0x%02x\n", cmd.initiator,\
				cmd.destination, cmd.opcode, cmd.parameters.data[0], cmd.parameters.data[1]);

			switch (cmd.opcode)
			{
			case HUDI_CEC_OPCODE_ACTIVE_SOURCE:
				hsvc_log(HSVC_LL_NOTICE, "\t OPCODE_ACTIVE_SOURCE");
				break;
			case HUDI_CEC_OPCODE_SYSTEM_STANDBY:
				hsvc_log(HSVC_LL_NOTICE, "\t CEC_OPCODE_SYSTEM_STANDBY");
				HdmiCecStop();
				EnterStandby();
				break;
			case HUDI_CEC_OPCODE_GIVE_POWER_STATUS:
				hsvc_log(HSVC_LL_NOTICE, "\t CEC_OPCODE_GIVE_POWER_STATUS");
				HdmiCecReportPowerStatus(cmd.initiator);
				break;
			case OPCODE_MENU_STATUS:
				hsvc_log(HSVC_LL_NOTICE, "\t CEC_OPCODE_MENU_STATUS dummy");
				break;
			case HUDI_CEC_OPCODE_VENDOR_COMMAND:
				hsvc_log(HSVC_LL_NOTICE, "\t CEC_OPCODE_VENDOR_COMMAND");
				//cec_report_cur_output_stauts(cur_dev_la);
				if (cmd.parameters.data[0] == 0x53)	{
					if (cmd.parameters.data[1] == 1) // polling
						hsvc_log(HSVC_LL_NOTICE, "Vendor not ACK");
				else if (cmd.parameters.data[1] == 0)
					hsvc_log(HSVC_LL_NOTICE, "Vendor ACK");
				}
				break;
			case HUDI_CEC_OPCODE_DEVICE_VENDOR_ID:
				hsvc_log(HSVC_LL_NOTICE, "\t CEC_OPCODE_DEVICE_VENDOR_ID dummy");
				break;
			case HUDI_CEC_OPCODE_GIVE_DEVICE_VENDOR_ID:
				hsvc_log(HSVC_LL_NOTICE, "\t CEC_OPCODE_GIVE_DEVICE_VENDOR_ID dummy");
				break;
			case HUDI_CEC_OPCODE_REPORT_PHYSICAL_ADDR:
				hsvc_log(HSVC_LL_NOTICE, "\t CEC_OPCODE_REPORT_PHYSICAL_ADDR dummy");
				break;
			case HUDI_CEC_OPCODE_TEXT_VIEW_ON:
				hsvc_log(HSVC_LL_NOTICE, "\t CEC_OPCODE_TEXT_VIEW_ON dummy");
				break;
			case HUDI_CEC_OPCODE_INACTIVE_SOURCE:
				hsvc_log(HSVC_LL_NOTICE, "\t CEC_OPCODE_INACTIVE_SOURCE dummy");
				break;
			default:
				hsvc_log(HSVC_LL_NOTICE, "\t Feature Abort");
				HdmiCecReportFeatureAbort(cmd.initiator);
				break;
			}
		}

		if (HDMI_RX_IS_PLUGIN() && !CEC_DEV_IS_ACTIVE()) {
			if (checkCount < 6000) {
				if (0 == checkCount % 500)
					HdmiCecStart();
				checkCount ++;
			}
		}

		if (!HDMI_RX_IS_PLUGIN())
			checkCount = 0;

		usleep(10*1000);
	}

	pthread_mutex_lock(&g_hdmiCecInfo->mutex);
	g_hdmiCecInfo->condFlag = 1;
	pthread_cond_signal(&g_hdmiCecInfo->exitCond);
	pthread_mutex_unlock(&g_hdmiCecInfo->mutex);

	hsvc_log(HSVC_LL_NOTICE, "%s exit", __func__);

	return NULL;
}

static int HdmiCecInit(void)
{
	pthread_t threadId = 0;
	pthread_attr_t attr;

	hsvc_log(HSVC_LL_NOTICE, "entering %s()!", __func__);
	if (g_hdmiCecInfo)
		return -1;

	g_hdmiCecInfo = (HdmiCecInfo*)malloc(sizeof(HdmiCecInfo));
	memset(g_hdmiCecInfo, 0, sizeof(HdmiCecInfo));

	hudi_cec_config_t config = { 0, };
	config.dev_path = "/dev/hdmi_rx";
	config.msgid_action = HUDI_CEC_MSGID_ACTION_CREATE;
	hudi_cec_open(&g_hdmiCecInfo->handle, &config);

	pthread_mutex_init(&g_hdmiCecInfo->mutex, NULL);
	pthread_cond_init(&g_hdmiCecInfo->exitCond, NULL);
	g_hdmiCecInfo->condFlag = 0;

	//create the message task
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
	pthread_create(&threadId, &attr, HdmiCecMsgTask, (HdmiCecInfo*)g_hdmiCecInfo);
	pthread_attr_destroy(&attr);
	g_hdmiCecInfo->threadId = threadId;

	return 0;
}

static int HdmiCecDeinit(void)
{
	hsvc_log(HSVC_LL_NOTICE, "entering %s()!", __func__);

	if (!g_hdmiCecInfo)
		return -1;

	CEC_EXIT_SET(1);

	pthread_mutex_lock(&g_hdmiCecInfo->mutex);
	while (0 == g_hdmiCecInfo->condFlag)
		pthread_cond_wait(&g_hdmiCecInfo->exitCond, &g_hdmiCecInfo->mutex);
	pthread_mutex_unlock(&g_hdmiCecInfo->mutex);

	HdmiCecStop();

	pthread_mutex_destroy(&g_hdmiCecInfo->mutex);
	pthread_cond_destroy(&g_hdmiCecInfo->exitCond);

	if (g_hdmiCecInfo->handle) {
		hudi_cec_close(g_hdmiCecInfo->handle);
		g_hdmiCecInfo->handle = NULL;
	}

	if (g_hdmiCecInfo)
		free(g_hdmiCecInfo);

	g_hdmiCecInfo = NULL;

	return 0;
}

static int HdmiCecScanDevices(void)
{
	hudi_cec_logical_addresses_t cecAddr = { 0, };

	if (hudi_cec_scan_devices(g_hdmiCecInfo->handle, &cecAddr))
		return -1;

	memset(&g_hdmiCecInfo->deviceRes, 0, sizeof(HdmiCecDevRes));
	for (int i = 0; i < HUDI_CEC_DEVICE_BROADCAST; i ++) {
		if(cecAddr.addresses[i] >= 1) {
			g_hdmiCecInfo->deviceRes.logicalAddr[g_hdmiCecInfo->deviceRes.count] = i;
			g_hdmiCecInfo->deviceRes.count ++;
		}
	}

	if (0 == g_hdmiCecInfo->deviceRes.count)
		return -1;

	return 0;
}

int HdmiCecPoweronDevices(hudi_handle handle, HdmiCecDevRes *devRes)
{
	int ret = -1;
	hudi_cec_power_status_e status  = HUDI_CEC_POWER_STATUS_UNKNOWN;

	for (int i = 0; i < devRes->count; i++)	{
		ret = hudi_cec_get_device_power_status(handle, devRes->logicalAddr[i], &status, 3000);
		if (ret < 0) {
			hsvc_log(HSVC_LL_ERROR, "%s  %d  ret : %d status:%d \n", __func__, __LINE__, ret, status);
			return ret;
		}

		if(status == HUDI_CEC_POWER_STATUS_STANDBY)	{
			ret = hudi_cec_poweron_device(handle, devRes->logicalAddr[i]);
			hsvc_log(HSVC_LL_ERROR, "%s  %d  addr:%d \n", __func__ , __LINE__, devRes->logicalAddr[i]);
		}
	}

	return ret;

}

static int HdmiCecSetActiveAddr(hudi_cec_logical_addresses_t *addr)
{
	for (int i = 1; i < HUDI_CEC_DEVICE_BROADCAST; i ++) {
		if (addr->addresses[i] > 1) {
			g_hdmiCecInfo->activeAddr = i;
			return 0;
		}
	}

	return -1;
}

static int HdmiCecStart(void)
{
	if (!g_hdmiCecInfo || CEC_DEV_IS_ACTIVE() || g_hdmiCecInfo->isStarting)
		return -1;

	int rc = -1;
	pthread_mutex_lock(&g_hdmiCecInfo->mutex);
	g_hdmiCecInfo->isStarting = 1;

	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	do {
		if (HdmiCecScanDevices())
			break;

		if (HdmiCecPoweronDevices(g_hdmiCecInfo->handle, &g_hdmiCecInfo->deviceRes))
			break;

		hudi_cec_logical_addresses_t addr;
		if (hudi_cec_get_active_devices(g_hdmiCecInfo->handle, &addr, 200))
			break;

		if (HdmiCecSetActiveAddr(&addr)) {
			CEC_DEV_BOARDCAST_SET(true);
		}

		CEC_DEV_ACTIVE_SET(true);

		rc = 0;
	} while (0);

	g_hdmiCecInfo->isStarting = 0;
	pthread_mutex_unlock(&g_hdmiCecInfo->mutex);

	printf("%s(), CEC start %s !!!\n", __func__, rc == 0 ? "SUCCESS" : "FAIL");

	return rc;
}

static int HdmiCecEnterStandby(void)
{
	if (!g_hdmiCecInfo || !g_hdmiCecInfo->handle)
		return -1;

	hudi_cec_standby_device(g_hdmiCecInfo->handle,HUDI_CEC_DEVICE_BROADCAST);

	HdmiCecDeinit();

	return 0;
}

static int HdmiCecKeyProc(HsvcHdmiRxMsgType keyType)
{
	int rc = -1;
	HdmiCecDevRes *desRes = &g_hdmiCecInfo->deviceRes;

	switch (keyType) {
	case HSVC_HDMIRX_CEC_MSG_KEY_VOL_UP: {
		if (CEC_DEV_IS_BOARDCAST()) {
			for (int i = 0; i < desRes->count; i ++)
				rc = hudi_cec_audio_volup(g_hdmiCecInfo->handle, desRes->logicalAddr[i]);
		} else {
			rc = hudi_cec_audio_volup(g_hdmiCecInfo->handle, g_hdmiCecInfo->activeAddr);
		}
		break;
	}
	case HSVC_HDMIRX_CEC_MSG_KEY_VOL_DOWN: {
		if (CEC_DEV_IS_BOARDCAST()) {
			for (int i = 0; i < desRes->count; i ++)
				rc = hudi_cec_audio_voldown(g_hdmiCecInfo->handle, desRes->logicalAddr[i]);
		} else {
			rc = hudi_cec_audio_voldown(g_hdmiCecInfo->handle, g_hdmiCecInfo->activeAddr);
		}
		break;
	}
	case HSVC_HDMIRX_CEC_MSG_KEY_MUTE: {
		if (CEC_DEV_IS_BOARDCAST()) {
			for (int i = 0; i < desRes->count; i ++)
				rc = hudi_cec_audio_toggle_mute(g_hdmiCecInfo->handle, desRes->logicalAddr[i]);
		} else {
			rc = hudi_cec_audio_toggle_mute(g_hdmiCecInfo->handle, g_hdmiCecInfo->activeAddr);
		}
		break;
	}
	case HSVC_HDMIRX_CEC_MSG_KEY_UP: {
		if (CEC_DEV_IS_BOARDCAST()) {
			for (int i = 0; i < desRes->count; i ++)
				rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
					desRes->logicalAddr[i], HUDI_CEC_USER_CONTROL_CODE_UP);
		} else {
			rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
				g_hdmiCecInfo->activeAddr, HUDI_CEC_USER_CONTROL_CODE_UP);
		}
		break;
	}
	case HSVC_HDMIRX_CEC_MSG_KEY_DOWN: {
		if (CEC_DEV_IS_BOARDCAST()) {
			for (int i = 0; i < desRes->count; i ++)
				rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
					desRes->logicalAddr[i], HUDI_CEC_USER_CONTROL_CODE_DOWN);
		} else {
			rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
				g_hdmiCecInfo->activeAddr, HUDI_CEC_USER_CONTROL_CODE_DOWN);
		}
		break;
	}
	case HSVC_HDMIRX_CEC_MSG_KEY_LEFT: {
		if (CEC_DEV_IS_BOARDCAST()) {
			for (int i = 0; i < desRes->count; i ++)
				rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
					desRes->logicalAddr[i], HUDI_CEC_USER_CONTROL_CODE_LEFT);
		} else {
			rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
				g_hdmiCecInfo->activeAddr, HUDI_CEC_USER_CONTROL_CODE_LEFT);
		}
		break;
	}
	case HSVC_HDMIRX_CEC_MSG_KEY_RIGHT: {
		if (CEC_DEV_IS_BOARDCAST()) {
			for (int i = 0; i < desRes->count; i ++)
				rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
					desRes->logicalAddr[i], HUDI_CEC_USER_CONTROL_CODE_RIGHT);
		} else {
			rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
				g_hdmiCecInfo->activeAddr, HUDI_CEC_USER_CONTROL_CODE_RIGHT);
		}
		break;
	}
	case HSVC_HDMIRX_CEC_MSG_KEY_ENTER: {
		if (CEC_DEV_IS_BOARDCAST()) {
			for (int i = 0; i < desRes->count; i ++)
				rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
					desRes->logicalAddr[i], HUDI_CEC_USER_CONTROL_CODE_ENTER);
		} else {
			rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
				g_hdmiCecInfo->activeAddr, HUDI_CEC_USER_CONTROL_CODE_ENTER);
		}
		break;
	}
	case HSVC_HDMIRX_CEC_MSG_KEY_EXIT: {
		if (CEC_DEV_IS_BOARDCAST()) {
			for (int i = 0; i < desRes->count; i ++)
				rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
					desRes->logicalAddr[i], HUDI_CEC_USER_CONTROL_CODE_EXIT);
		} else {
			rc = hudi_cec_key_press_through(g_hdmiCecInfo->handle,
				g_hdmiCecInfo->activeAddr, HUDI_CEC_USER_CONTROL_CODE_EXIT);
		}
		break;
	}
	default:
		rc = -1;
		break;
	}

	return rc;
}

static int HdmiCecStop(void)
{
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);

	if (g_hdmiCecInfo) {
		g_hdmiCecInfo->activeAddr = 0;
	}

	CEC_DEV_BOARDCAST_SET(false);

	CEC_DEV_ACTIVE_SET(false);

	return 0;
}
