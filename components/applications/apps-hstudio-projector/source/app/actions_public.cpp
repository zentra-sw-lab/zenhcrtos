/* actions_public.cpp */
#include <cstring>
#include <hsvc/hsvc_api.hpp>
#include "lvgl/lvgl.h"
#include "actions_public.hpp"

extern "C" {
#include <stdio.h>
#ifdef __linux__
#include <sys/msg.h>
#endif
}

static volatile bool g_actions_key_disable = false;

extern "C" {

void actions_set_key_disable(bool disable)
{
	g_actions_key_disable = disable;
}

bool actions_get_key_disable(void)
{
	return g_actions_key_disable;
}

void actions_watchdog_stop(void)
{
	HSVC::SysMgrApi sys_mgr;
	sys_mgr.WatchdogStop();
}

}

HsvcChipId actions_get_chip_id(void)
{
	static volatile int g_chip_id = -1;
	if (g_chip_id >= 0)
		return (HsvcChipId)g_chip_id;

	HSVC::SysMgrApi sys_api;
	HsvcChipId chip_id;
	sys_api.GetChipId(chip_id);
	g_chip_id = (int)chip_id;

	return (HsvcChipId)g_chip_id;
}

#ifdef __linux__

#define MAX_MSG_SIZE    256
typedef struct {
	long type;
	char buff[MAX_MSG_SIZE];
} msg_queue_t;

static int actions_message_create(int msg_count, int msg_length)
{
	(void)msg_count;
	(void)msg_length;

	int msgid = -1;
	int count = 0;

	do {
		msgid = msgget(IPC_PRIVATE, 0666 | IPC_CREAT);
		if (msgid > 0)
			break;
		else if (msgid == 0)
			msgctl(msgid, IPC_RMID, NULL);
	} while (count++ < 5);

	if (msgid > 0) {
		return msgid;
	} else {
		printf("%s(), line:%d. msgget failed\n", __func__, __LINE__);
		perror("msgget failed");
		return -1;
	}
}

static int actions_message_delete(int msg_id)
{
	if (msgctl(msg_id, IPC_RMID, NULL) == -1) {
		printf("msg delete failed\n");
		return -1;
	}

	return 0;
}

static int actions_message_send(int msg_id, const void *msg, int length)
{
	if (length >= (MAX_MSG_SIZE - 1)) {
		printf("Message size too large!\n");
		return -1;
	}

	msg_queue_t msg_queue;
	msg_queue.type = 1;
	memcpy(msg_queue.buff, msg, length);

	if (msgsnd(msg_id, (void *)&msg_queue, length, 0) == -1) {
		perror("msgsnd failed");
		return -1;
	}

	return 0;
}

static int actions_message_receive(int msg_id, void *msg, int length)
{
	msg_queue_t msg_queue;

	if (msgrcv(msg_id, (void *)&msg_queue, length, 0, IPC_NOWAIT) == -1)
		return -1;
	memcpy(msg, msg_queue.buff, length);

	return 0;
}

#ifdef BR2_PACKAGE_APPMANAGER

#ifdef CONFIG_APPS_MGR_MSG_KEY
  #define APP_QUEUE_KEY   CONFIG_APPS_MGR_MSG_KEY
#else
  #define APP_QUEUE_KEY   12345678
#endif

static int actions_message_create_by_key(uint32_t key)
{
	int msgid = -1;
	int count = 0;

	do {
		msgid = msgget((key_t)key, 0666 | IPC_CREAT);
		if (msgid > 0)
			break;
		else if (msgid == 0)
			msgctl(msgid, IPC_RMID, NULL);
	} while (count++ < 5);

	if (msgid > 0) {
		return msgid;
	} else {
		printf("%s(), line:%d. msgget failed\n", __func__, __LINE__);
		perror("msgget failed");
		return -1;
	}
}

static int actions_app_command_send(const char *cmd)
{
	static volatile int app_msg_id = 0;

	if (app_msg_id <= 0) {
		app_msg_id = actions_message_create_by_key(APP_QUEUE_KEY);
		if (app_msg_id < 0)
			return -1;
	}

	return actions_message_send(app_msg_id, cmd, strlen(cmd));
}

#ifdef BR2_PACKAGE_MAIN_APP_NAME
#define HC_APP_NAME BR2_PACKAGE_MAIN_APP_NAME
#else
#define HC_APP_NAME "hstudioapp-projector"
#endif

#ifdef CONFIG_HCAPP_NAME_UPGRADE
#define HC_APP_UPGRADE CONFIG_HCAPP_NAME_UPGRADE
#else
#define HC_APP_UPGRADE "upgradeapp"
#endif

extern "C" {

int actions_app_command_upgrade(const char *url)
{
	int rc = -1;
	char upgrade_cmd[256];

	HSVC::DisplayPropertyApi dis_pro;
	HsvcMultiDisSrc ui_dis_src;
	dis_pro.GetDisplayMultiScreen(MULTI_DIS_UI1, ui_dis_src);

	HSVC::DisMgrApi dis_api;
	HsvcFbScaleParam fb_scale;
	HsvcDisplayMgrFlipParam flip_param;

	rc = dis_api.GetFlipParam(flip_param, ui_dis_src.disType);
	rc |= dis_api.GetFbScale(fb_scale);

	if (0 == rc) {
		snprintf(upgrade_cmd, sizeof(upgrade_cmd),
			"upgrade -k %s -s %s -u %s -z %hd,%hd,%hd,%hd,%hd,%hd -f %d,%d,%d",
			HC_APP_NAME, HC_APP_UPGRADE, url,
			fb_scale.left, fb_scale.top, fb_scale.hDiv, fb_scale.vDiv,
			fb_scale.hMul, fb_scale.vMul,
			flip_param.fbRotate, flip_param.horizontalMirror, flip_param.verticalMirror);
	} else {
		snprintf(upgrade_cmd, sizeof(upgrade_cmd),
			"upgrade -k %s -s %s -u %s", HC_APP_NAME, HC_APP_UPGRADE, url);
	}

	return actions_app_command_send(upgrade_cmd);
}

}

#endif

#endif
