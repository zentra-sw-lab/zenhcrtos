#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <stdbool.h>
#include <pthread.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <malloc.h>

#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/dis.h>
#include <hcuapi/viddec.h>
#include <hcuapi/fb.h>
#include <hcuapi/gpio.h>
#include <hcuapi/pinpad.h>
#include <hcuapi/vindvp.h>
#include <hcuapi/tvtype.h>
#include <dt-bindings/gpio/gpio.h>

#include <kernel/lib/console.h>
#include <nuttx/wqueue.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/lib/libfdt/libfdt.h>

#include <hsvc_property.h>
#include <hsvc_cast_hid.h>
#include <log_inner.h>
#include <hsvc_cvbsrx.h>
#include <hsvc_reverse.h>
#include <log_inner.h>
#include <hsvc_display_mgr.h>
#include <hsvc_bt.h>
#include "errno.h"
#include <hudi/hudi_bluetooth.h>
#define HSVC_REVERSE_SERVICE "REVERSE"

#define ReverseRotate_270 270
#define reverseger_on_delay 1
//#define STABLE_THRESHOLD  0  /* 连续3次检测到相同状态才认为稳定 */
static unsigned int g_auto_detect = 0;
struct car_reverse_info {
	pthread_t thread_id;
	char thread_run;

	char camera_type[32];
	int reverse_pin;
	unsigned int reverse_pin_polar;
	int power_pin;
	unsigned int power_pin_active;
	unsigned int rotate;
	unsigned int mirror;
	unsigned int return_delay;
	char preview;
	char stop_preview;
	char detect; /* 0 : No reverse detected ;  1 : reverse detected*/
	int lastState;
	char stableCount;
	int g_lastGpioState;

	char reverse_bt_status;
	int reverse_bt_pin;
	unsigned int reverse_bt_pin_active;
	char reverse_check_bt; //1:bt check 0:soc check

	int vin_dvp_fd;
	enum TVTYPE tv_sys;
	enum VINDVP_VIDEO_DATA_PATH vpath;
	unsigned int combine_mode;
	enum VINDVP_BG_COLOR bg_color;
	int stop_mode;
	struct vindvp_to_display_info dis_info;
	char service_ready;
};
#ifdef CONFIG_HSVC_BT_AB5602
extern int hudi_bluetooth_ab5602_gpio_backdet_get(hudi_bluetooth_backdet_status_e *status);
#endif
static struct car_reverse_info g_car_reverse_info = { 0 };
static HsvcReverseDisInitArgs Flip;
static bool g_normal_cvbs_switch = false;
static char Hsvc_into_reverse = 0;
pthread_mutex_t Reverse_mutex;
static bool ReverseGetTvDecStatus(void);
static bool ReverseGetTvDecIsResumeStatus(void);
static int dvp_camera_start(void);
static int dvp_camera_stop(void);
static int car_reverse_parse_config(void)
{
	static int np = -1;
	static int rotate_np = -1;
	int ret = 0;
	const char *status;

	np = fdt_get_node_offset_by_path("/hcrtos/car_reverse");
	if (np < 0) {
		hsvc_log(HSVC_LL_ERROR, " fdt_get_node_offset_by_path failed\n");
		return -1;
	}

	rotate_np = fdt_get_node_offset_by_path("/hcrtos/rotate");
	if (rotate_np < 0) {
		hsvc_log(HSVC_LL_ERROR, " fdt_get_node_offset_by_path failed\n");
		return -1;
	}

	ret = fdt_get_property_string_index(np, "status", 0, &status);
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, " fdt_get_property_u_32_index status failed\n");
	}

	if (strcmp(status, "okay")) {
		hsvc_log(HSVC_LL_ERROR, " car_reverse is disable\n");
		return -1;
	}

#ifdef CONFIG_BR2_PACKAGE_HSVC_REVERSING_CAMERA_DVP
	strcpy(g_car_reverse_info.camera_type, "dvp");
	hsvc_log(HSVC_LL_DEBUG, "camera_type=dvp (from menuconfig)\n");
#elif defined(CONFIG_BR2_PACKAGE_HSVC_REVERSING_CAMERA_CVBS)
	strcpy(g_car_reverse_info.camera_type, "cvbs");
	hsvc_log(HSVC_LL_DEBUG, "camera_type=cvbs (from menuconfig)\n");
#elif defined(CONFIG_BR2_PACKAGE_HSVC_REVERSING_CAMERA_USB)
	strcpy(g_car_reverse_info.camera_type, "usb");
	hsvc_log(HSVC_LL_DEBUG, "camera_type=usb (from menuconfig)\n");
#else
	hsvc_log(HSVC_LL_ERROR, "No camera type selected in menuconfig\n");
	return -1;
#endif

	ret = fdt_get_property_u_32_index(np, "reverse_pin", 0, (u32 *)(&g_car_reverse_info.reverse_pin));
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, " fdt_get_property_u_32_index reverse_pin failed\n");
		g_car_reverse_info.reverse_pin = -1;
	}

	ret = fdt_get_property_u_32_index(np, "reverse_pin_polar", 0, &g_car_reverse_info.reverse_pin_polar);
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, " fdt_get_property_u_32_index reverse_pin_polar failed\n");
	}

	ret = fdt_get_property_u_32_index(np, "power_pin", 0, (u32 *)(&g_car_reverse_info.power_pin));
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, " fdt_get_property_u_32_index power_pin failed\n");
		g_car_reverse_info.power_pin = -1;
	}

	ret = fdt_get_property_u_32_index(np, "power_pin_active", 1, (u32 *)(&g_car_reverse_info.power_pin_active));
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, "fdt_get_property_u_32_index power_pin_active failed\n");
	}

	if (g_car_reverse_info.power_pin_active == GPIO_ACTIVE_LOW) {
		g_car_reverse_info.power_pin_active = 0;
	} else {
		g_car_reverse_info.power_pin_active = 1;
	}

	ret = fdt_get_property_u_32_index(rotate_np, "rotate", 0, &g_car_reverse_info.rotate);
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, "fdt_get_property_u_32_index rotate failed\n");
	}

	ret = fdt_get_property_u_32_index(np, "mirror", 0, &g_car_reverse_info.mirror);
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, "fdt_get_property_u_32_index mirror failed\n");
	}

	ret = fdt_get_property_u_32_index(np, "return_delay", 0, &g_car_reverse_info.return_delay);
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, " fdt_get_property_u_32_index return_delay failed\n");
	}

	ret = fdt_get_property_string_index(np, "reverse_bt_status", 0, &status);
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, " fdt_get_property_u_32_index reverse_bt_status failed\n");
	}

	if (strcmp(status, "okay")) {
		hsvc_log(HSVC_LL_ERROR, " reverse_bt_status is disable\n");
	} else {
		g_car_reverse_info.reverse_bt_status = true;
	}

	ret = fdt_get_property_u_32_index(np, "reverse_bt_pin_active", 0,
					  (u32 *)(&g_car_reverse_info.reverse_bt_pin_active));
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, "fdt_get_property_u_32_index reverse_bt_pin_active failed\n");
	}

	ret = fdt_get_property_u_32_index(np, "reverse_bt_pin", 0, (u32 *)(&g_car_reverse_info.reverse_bt_pin));
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, " fdt_get_property_u_32_index reverse_bt_pin failed\n");
		g_car_reverse_info.reverse_bt_pin = -1;
	}

	ret = fdt_get_property_string_index(np, "reverse_check_bt", 0, &status);
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, " fdt_get_property_u_32_index reverse_check_bt failed\n");
	}

	if (strcmp(status, "okay")) {
		hsvc_log(HSVC_LL_ERROR, " reverse_check_bt is disable\n");
	} else {
		g_car_reverse_info.reverse_check_bt = true;
	}

	hsvc_log(HSVC_LL_DEBUG, "camera_type=%s\n", g_car_reverse_info.camera_type);
	hsvc_log(HSVC_LL_DEBUG, "reverse_pin=%d\n", g_car_reverse_info.reverse_pin);
	hsvc_log(HSVC_LL_DEBUG, "reverse_pin_polar=%u\n", g_car_reverse_info.reverse_pin_polar);
	hsvc_log(HSVC_LL_DEBUG, "power_pin=%d\n", g_car_reverse_info.power_pin);
	hsvc_log(HSVC_LL_DEBUG, "power_pin_polar=%u\n", g_car_reverse_info.power_pin_active);
	hsvc_log(HSVC_LL_DEBUG, "rotate=%u\n", g_car_reverse_info.rotate);
	hsvc_log(HSVC_LL_DEBUG, "mirror=%u\n", g_car_reverse_info.mirror);
	hsvc_log(HSVC_LL_DEBUG, "return_delay=%u\n", g_car_reverse_info.return_delay);

	hsvc_log(HSVC_LL_DEBUG, "reverse_bt_status=%u\n", g_car_reverse_info.reverse_bt_status);
	hsvc_log(HSVC_LL_DEBUG, "reverse_bt_pin_active=%u\n", g_car_reverse_info.reverse_bt_pin_active);
	hsvc_log(HSVC_LL_DEBUG, "reverse_bt_pin=%u\n", g_car_reverse_info.reverse_bt_pin);
	hsvc_log(HSVC_LL_DEBUG, "reverse_check_bt=%u\n", g_car_reverse_info.reverse_check_bt);
	return 0;
}

static int reverse_pin_init(void)
{
	if (g_car_reverse_info.reverse_pin >= 0) {
		gpio_configure(g_car_reverse_info.reverse_pin, GPIO_DIR_INPUT);
	}

	/* power on */
	if (g_car_reverse_info.power_pin >= 0) {
		gpio_configure(g_car_reverse_info.power_pin, GPIO_DIR_OUTPUT);
		// gpio_set_output(g_car_reverse_info.power_pin, g_car_reverse_info.power_pin_active);
	}
	g_car_reverse_info.g_lastGpioState = 3;
	g_car_reverse_info.vin_dvp_fd = -1;
	return 0;
}

static int get_reverse_detect(void)
{
	int pin_value = 0;
#ifdef CONFIG_HSVC_BT_AB5602
	hudi_bluetooth_backdet_status_e status = HUDI_BLUETOOTH_BACKDET_OFF;
#endif
	if (g_auto_detect) {
		return g_car_reverse_info.detect;
	}
	if (g_car_reverse_info.service_ready == 0) {
		return g_car_reverse_info.detect;
	}
	if ((g_car_reverse_info.reverse_pin < 0) && (g_car_reverse_info.reverse_check_bt == false)) {
		g_car_reverse_info.detect = 0;
		return g_car_reverse_info.detect;
	}
	if (g_car_reverse_info.reverse_check_bt == true) {
#ifdef CONFIG_HSVC_BT_AB5602
		hudi_bluetooth_ab5602_gpio_backdet_get(&status); //获取蓝牙gpio的状态
		pin_value = status;
		if (ReverseGetTvDecStatus() == false) {
			return;
		}
#endif
	} else {
		pin_value = gpio_get_input(g_car_reverse_info.reverse_pin); //获取普通gpio的状态
	}

	if (pin_value == g_car_reverse_info.lastState) {
		g_car_reverse_info.stableCount++;
		if (g_car_reverse_info.stableCount >= 125) {
			g_car_reverse_info.stableCount = 0;
		}
	} else {
		g_car_reverse_info.stableCount = 0;
	}

	g_car_reverse_info.lastState = pin_value;

	// 根据当前电平值计算倒车状态
	int new_detect;
	if (g_car_reverse_info.reverse_pin_polar) {
		new_detect = pin_value ? REVERSEGEAR_OFF : REVERSEGEAR_ON;
	} else {
		new_detect = pin_value;
	}

	// 如果屏幕在倒车模式，重置标志位（允许下次退出时重新触发）
	if (g_car_reverse_info.preview == 1) {
		Hsvc_into_reverse = 0;
	}

	// 以下情况需要上报倒车消息：
	// 1. 倒车状态发生变化
	// 2. 电平是倒车状态，但屏幕不在倒车模式，且未上报过（防止频繁上报）
	bool need_notify = false;

	if (new_detect != g_car_reverse_info.detect) {
		need_notify = true; // 状态变化需要上报
	} else if ((new_detect == REVERSEGEAR_ON) && (g_car_reverse_info.preview == 0) && (Hsvc_into_reverse <= 2)) {
		need_notify = true; // 电平是倒车但屏幕不在倒车模式，且未上报过
	}

	if (need_notify) {
		// 检查防抖阈值
		if (new_detect == REVERSEGEAR_OFF) {
			if (g_car_reverse_info.stableCount < g_car_reverse_info.return_delay) {
				return g_car_reverse_info.detect;
			}
		} else if (new_detect == REVERSEGEAR_ON) {
			if (g_car_reverse_info.stableCount < reverseger_on_delay) {
				return g_car_reverse_info.detect;
			}
		}

		// 更新状态并发布通知
		pthread_mutex_lock(&Reverse_mutex);
		g_car_reverse_info.detect = new_detect;
		pthread_mutex_unlock(&Reverse_mutex);

		hsvc_log(HSVC_LL_DEBUG, "\n%s:%d: send TOPIC_HSVC_REVERSE_NOTIFY, detect=%d, preview=%d\n", __func__,
			 __LINE__, g_car_reverse_info.detect, g_car_reverse_info.preview);
		Topic topic = TOPIC_HSVC_REVERSE_NOTIFY;
		HsvcReverseNotifyTopic notify = { 0 };
		notify.notifyType = HSVC_Reverse_NOTIFY_GPIO_RES;
		notify.serverdata.dat = g_car_reverse_info.detect;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		g_car_reverse_info.g_lastGpioState = pin_value;

		// 如果是倒车状态且屏幕不在倒车模式，设置标志位防止重复上报
		if ((new_detect == REVERSEGEAR_ON) && (g_car_reverse_info.preview == 0)) {
			Hsvc_into_reverse++;
		}
	}
	// hsvc_log("%s:%d: detect=%d\n", __func__, __LINE__, g_car_reverse_info.detect);
	return g_car_reverse_info.detect;
}

static void ReverseSetCvbsCallback(const Request *request, const Response *response)
{
	int *result = (int *)request->opaque;
	if (result) {
		*result = (int)response->data;
	}
}
static int ReverseSetCvbs(HsvcCvbsRxMsgType type)
{
	Identity CvbsId = INVALID_IDENTITY;
	Request request = { 0 };
	int serviceResult = -1;
	CvbsId = SAMGR_GetIdentity(HSVC_CVBSRX_SERVICE, NULL);
	if (INVALID_INDEX == CvbsId.serviceId)
		return -1;

	if (type == HSVC_CVBSRX_MSG_START) {
		HsvcReverseDisInitArgs *req = malloc(sizeof(*req));
		if (!req)
			return -ENOMEM;
		memcpy(req, &Flip, sizeof(*req));
		request.msgId = type;
		request.len = sizeof(*req);
		request.data = req;
	} else if (type == HSVC_CVBSRX_MSG_START_PND) {
		int resLen = sizeof(HsvcReverseDisInitArgs);
		HsvcReverseDisInitArgs *req = malloc(sizeof(HsvcReverseDisInitArgs));
		if (!req)
			return -ENOMEM;
		memcpy(req, &Flip, sizeof(HsvcReverseDisInitArgs));
		req->ispause = true;
		request.msgId = type;
		request.data = req;
		request.len = resLen;
	} else if (type == HSVC_CVBSRX_MSG_RESUME) {
		int resLen = sizeof(HsvcReverseDisInitArgs);
		HsvcReverseDisInitArgs *req = malloc(sizeof(HsvcReverseDisInitArgs));
		if (!req)
			return -ENOMEM;
		memcpy(req, &Flip, sizeof(HsvcReverseDisInitArgs));
		req->ispause = false;
		request.msgId = type;
		request.len = resLen;
		request.data = req;
	} else if (type == HSVC_CVBSRX_MSG_PAUSE) {
		request.msgId = type;
		request.len = 0;
		request.data = NULL;
	} else if (type == HSVC_CVBSRX_MSG_STOP) {
		request.msgId = type;
		request.len = 0;
		request.data = g_normal_cvbs_switch ? (void *)1 : NULL;
	} else if (type == HSVC_CVBSRX_MSG_STOP_PND) {
		request.msgId = type;
		request.len = 0;
		request.data = NULL;
	}

	request.opaque = (uint32)&serviceResult;
	SAMGR_SendRequestSync((const Identity *)&CvbsId, &request, ReverseSetCvbsCallback);
	return serviceResult;
}

static char ReverseSetBluetoothExtioFunc(int pinpad, HsvcBtExtioFunc func)
{
	Identity BtId = INVALID_IDENTITY;

	BtId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	if (INVALID_INDEX == BtId.serviceId)
		return -1;

	HsvcBtExtioFuncReq *req = (HsvcBtExtioFuncReq *)malloc(sizeof(HsvcBtExtioFuncReq));
	if (!req)
		return -ENOMEM;
	int resLen = sizeof(HsvcBtExtioFuncReq);
	req->extio = (HsvcBtExtio)pinpad;
	req->func = func;

	Request request = {
		.msgId = HSVC_BT_MSG_SET_EXTIO_FUNC,
		.len = resLen,
		.data = req,
	};
	return SAMGR_SendRequest((const Identity *)&BtId, &request, NULL);
}

static char ReverseSetBluetoothExtioOutput(int pinpad, int value)
{
	Identity BtId = INVALID_IDENTITY;

	BtId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	if (INVALID_INDEX == BtId.serviceId)
		return -1;

	HsvcBtExtioItem *req = (HsvcBtExtioItem *)malloc(sizeof(HsvcBtExtioItem));
	if (!req)
		return -ENOMEM;
	int resLen = sizeof(HsvcBtExtioItem);
	req->extio = (HsvcBtExtio)pinpad;
	req->value = value;

	Request request = {
		.msgId = HSVC_BT_MSG_SET_EXTIO_OUTPUT,
		.len = resLen,
		.data = req,
	};
	return SAMGR_SendRequest((const Identity *)&BtId, &request, NULL);
}
static bool ReverseGetTvDecStatus(void)
{
	Identity CvbsId = INVALID_IDENTITY;
	Request request = { 0 };
	int serviceResult = -1;

	CvbsId = SAMGR_GetIdentity(HSVC_CVBSRX_SERVICE, NULL);
	if (INVALID_INDEX == CvbsId.serviceId) {
		hsvc_log(HSVC_LL_ERROR, "Failed to get CVBSRX service identity\n");
		return false;
	}

	request.msgId = HSVC_CVBSRX_MSG_GET_TV_DEC_STATUS;
	request.len = 0;
	request.data = NULL;
	request.opaque = (uint32)&serviceResult;

	SAMGR_SendRequestSync((const Identity *)&CvbsId, &request, ReverseSetCvbsCallback);

	return (serviceResult == 1) ? true : false;
}
static bool ReverseGetTvDecIsResumeStatus(void)
{
	Identity CvbsId = INVALID_IDENTITY;
	Request request = { 0 };
	int serviceResult = -1;

	CvbsId = SAMGR_GetIdentity(HSVC_CVBSRX_SERVICE, NULL);
	if (INVALID_INDEX == CvbsId.serviceId) {
		hsvc_log(HSVC_LL_ERROR, "Failed to get CVBSRX service identity\n");
		return false;
	}

	request.msgId = HSVC_CVBSRX_MSG_GET_TV_DEC_IS_RESUME_STATUS;
	request.len = 0;
	request.data = NULL;
	request.opaque = (uint32)&serviceResult;

	SAMGR_SendRequestSync((const Identity *)&CvbsId, &request, ReverseSetCvbsCallback);

	return (serviceResult == 1) ? true : false;
}
static bool ReverseGetCameraIsOutput(void)
{
#ifdef CONFIG_BR2_PACKAGE_HSVC_REVERSING_CAMERA_DVP
	return (g_car_reverse_info.preview == 1) ? true : false;
#else
	return ReverseGetTvDecIsResumeStatus();//是否有出图
#endif
}
static int car_camera_prepare(void)
{
#ifdef CONFIG_BR2_PACKAGE_HSVC_REVERSING_CAMERA_DVP
	return 0;
#else
	if (g_normal_cvbs_switch)
		return 1;
	if (ReverseGetTvDecIsResumeStatus())
		return 1;
	return ReverseSetCvbs(HSVC_CVBSRX_MSG_START_PND);
#endif
}
static int car_camera_start(void)
{
	int ret = 0;

#ifdef CONFIG_BR2_PACKAGE_HSVC_REVERSING_CAMERA_DVP
	ret = dvp_camera_start();
	if (ret == 0) {
		pthread_mutex_lock(&Reverse_mutex);
		g_car_reverse_info.preview = 1;
		pthread_mutex_unlock(&Reverse_mutex);
	} else {
		hsvc_log(HSVC_LL_DEBUG, "dvp_camera_start failed\n");
		return -1;
	}
	return 1;
#else
	if (g_normal_cvbs_switch) {
		if (ReverseGetTvDecStatus()) {
			hsvc_log(HSVC_LL_ERROR, "normal CVBS START blocked: decoder still open\n");
			return -1;
		}
		ret = ReverseSetCvbs(HSVC_CVBSRX_MSG_START);
		if (ret == 0) {
			pthread_mutex_lock(&Reverse_mutex);
			g_car_reverse_info.preview = 1;
			pthread_mutex_unlock(&Reverse_mutex);
		}
		return ret == 0 ? 1 : ret;
	}

	if (!ReverseGetTvDecStatus()) {
		ret = ReverseSetCvbs(HSVC_CVBSRX_MSG_START_PND);
		// if (ret > 0) {
		// 	pthread_mutex_lock(&Reverse_mutex);
		// 	g_car_reverse_info.preview = 1;
		// 	pthread_mutex_unlock(&Reverse_mutex);
		// }
	} else {
		ret = ReverseSetCvbs(HSVC_CVBSRX_MSG_RESUME);
		if (ret > 0) {
			pthread_mutex_lock(&Reverse_mutex);
			g_car_reverse_info.preview = 1;
			pthread_mutex_unlock(&Reverse_mutex);
		}
	}

	if (ret < 0) {
		hsvc_log(HSVC_LL_DEBUG, "car_reverse_start failed\n");
		return -1;
	}

	return ret;
#endif
}

static int car_camera_stop(void)
{
	int ret = 0;

#ifdef CONFIG_BR2_PACKAGE_HSVC_REVERSING_CAMERA_DVP
	ret = dvp_camera_stop();
	pthread_mutex_lock(&Reverse_mutex);
	g_car_reverse_info.preview = 0;
	pthread_mutex_unlock(&Reverse_mutex);
	return ret;
#else
	if (g_normal_cvbs_switch) {
		ret = ReverseGetTvDecStatus() ? ReverseSetCvbs(HSVC_CVBSRX_MSG_STOP) : 0;
		if (ret == 0) {
			pthread_mutex_lock(&Reverse_mutex);
			g_car_reverse_info.preview = 0;
			pthread_mutex_unlock(&Reverse_mutex);
		}
		return ret;
	}
	ret = ReverseSetCvbs(HSVC_CVBSRX_MSG_PAUSE);
	if (ret != 0) {
		hsvc_log(HSVC_LL_DEBUG, "car_reverse_stop failed\n");
		return -1;
	}
	pthread_mutex_lock(&Reverse_mutex);
	g_car_reverse_info.preview = 0;
	pthread_mutex_unlock(&Reverse_mutex);
	return ret;
#endif
}

static int car_reverse_power_on(void)
{
	int ret = 0;
	//给摄像头供电
	gpio_set_output(g_car_reverse_info.power_pin, g_car_reverse_info.power_pin_active);

	if (g_car_reverse_info.reverse_bt_status == true) {
		ret = ReverseSetBluetoothExtioFunc(g_car_reverse_info.reverse_bt_pin, HSVC_BT_EXTIO_FUNC_OUTPUT);
		if (ret != 0) {
			hsvc_log(HSVC_LL_ERROR, "ReverseSetBluetoothExtioFunc failed\n");
			return -1;
		}
		ret = ReverseSetBluetoothExtioOutput(g_car_reverse_info.reverse_bt_pin,
						     g_car_reverse_info.reverse_bt_pin_active);
		if (ret != 0) {
			hsvc_log(HSVC_LL_ERROR, "ReverseSetBluetoothExtioOutput failed\n");
			return -1;
		}
	}
	return ret;
}

static int car_reverse_power_off(void)
{
	int ret = 0;
	//power off
	gpio_set_output(g_car_reverse_info.power_pin, (!g_car_reverse_info.power_pin_active));

	if (g_car_reverse_info.reverse_bt_status == true) {
		ret = ReverseSetBluetoothExtioFunc(g_car_reverse_info.reverse_bt_pin, HSVC_BT_EXTIO_FUNC_OUTPUT);
		if (ret != 0) {
			hsvc_log(HSVC_LL_ERROR, "ReverseSetBluetoothExtioFunc failed\n");
			return -1;
		}
		ret = ReverseSetBluetoothExtioOutput(g_car_reverse_info.reverse_bt_pin,
						     !g_car_reverse_info.reverse_bt_pin_active);
		if (ret != 0) {
			hsvc_log(HSVC_LL_ERROR, "ReverseSetBluetoothExtioOutput failed\n");
			return -1;
		}
	}
	return ret;
}

static void *car_reverse_thread(void *arg)
{
	int ret = 0;
	hsvc_log(HSVC_LL_DEBUG, "slave car_reverse_thread start\n");
	// usleep(3000000);
	g_car_reverse_info.thread_run = 1;
	while (g_car_reverse_info.thread_run) {
		get_reverse_detect();
		usleep(500000);
	}
	g_car_reverse_info.thread_run = 0;
	hsvc_log(HSVC_LL_DEBUG, "slave car_reverse_thread stop\n");
	return NULL;
}

int car_reverse_init(void)
{
	pthread_attr_t attr;
	int ret = 0;
	pthread_mutex_init(&Reverse_mutex, NULL);
	memset(&g_car_reverse_info, 0, sizeof(struct car_reverse_info));
	g_car_reverse_info.vin_dvp_fd = -1;
	g_car_reverse_info.service_ready = 0;
	ret = car_reverse_parse_config();
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, "\n car_reverse_parse_config failed\n");
		pthread_mutex_destroy(&Reverse_mutex);
		return -1;
	}
	reverse_pin_init();
	/* create car_reverse thread */
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED); //release task resource itself
	if (pthread_create(&g_car_reverse_info.thread_id, &attr, car_reverse_thread, NULL)) {
		hsvc_log(HSVC_LL_ERROR, " car_reverse_thread create failed\n");
	}
	pthread_attr_destroy(&attr);
	return 0;
}

static int dvp_camera_start(void)
{
	int ret = 0;

	if (g_car_reverse_info.vin_dvp_fd < 0) {
		g_car_reverse_info.vin_dvp_fd = open("/dev/vindvp", O_RDWR);
		if (g_car_reverse_info.vin_dvp_fd < 0) {
			hsvc_log(HSVC_LL_ERROR, "open /dev/vindvp failed\n");
			return -1;
		}
	}

	g_car_reverse_info.vpath = VINDVP_VIDEO_TO_DE;
	g_car_reverse_info.combine_mode = VINDVP_COMBINED_MODE_DISABLE;
	g_car_reverse_info.bg_color = VINDVP_BG_COLOR_BLACK;
	g_car_reverse_info.stop_mode = VINDVP_BLACK_SRCREEN_ANYWAY;
	g_car_reverse_info.tv_sys = TV_NTSC;

	g_car_reverse_info.dis_info.dis_type = DIS_TYPE_HD;

	switch (Flip.dis_layer) {
	case HSVC_DIS_LAYER_MAIN:
		g_car_reverse_info.dis_info.dis_layer = DIS_LAYER_MAIN;
		break;
	case HSVC_DIS_LAYER_AUXP:
		g_car_reverse_info.dis_info.dis_layer = DIS_LAYER_AUXP;
		break;
	default:
		g_car_reverse_info.dis_info.dis_layer = DIS_LAYER_AUXP;
		break;
	}

	ret |= ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_SET_VIDEO_DATA_PATH, g_car_reverse_info.vpath);
	ret |= ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_SET_COMBINED_MODE, g_car_reverse_info.combine_mode);
	ret |= ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_SET_BG_COLOR, g_car_reverse_info.bg_color);
	ret |= ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_SET_VIDEO_STOP_MODE, g_car_reverse_info.stop_mode);
	ret |= ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_SET_DISPLAY_INFO, &g_car_reverse_info.dis_info);

	if (g_car_reverse_info.rotate == ReverseRotate_270) {
		unsigned int rotate_mode = ROTATE_TYPE_270;
		unsigned int mirror_mode =
			(Flip.mirror == MIRROR_TYPE_LEFTRIGHT) ? MIRROR_TYPE_LEFTRIGHT : MIRROR_TYPE_NONE;
		ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_SET_VIDEO_ROTATE_MODE, rotate_mode);
		ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_SET_VIDEO_MIRROR_MODE, mirror_mode);
	} else {
		ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_SET_VIDEO_ROTATE_MODE, Flip.rotate);
		ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_SET_VIDEO_MIRROR_MODE, Flip.mirror);
	}

	ret |= ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_START, g_car_reverse_info.tv_sys);
	if (ret != 0) {
		hsvc_log(HSVC_LL_ERROR, "VINDVP_START failed\n");
		close(g_car_reverse_info.vin_dvp_fd);
		g_car_reverse_info.vin_dvp_fd = -1;
		return -1;
	}

	hsvc_log(HSVC_LL_DEBUG, "DVP camera started\n");
	printf("\n DVP camera started\n");
	return 0;
}

static int dvp_camera_stop(void)
{
	if (g_car_reverse_info.vin_dvp_fd >= 0) {
		ioctl(g_car_reverse_info.vin_dvp_fd, VINDVP_STOP);
		close(g_car_reverse_info.vin_dvp_fd);
		g_car_reverse_info.vin_dvp_fd = -1;
		hsvc_log(HSVC_LL_DEBUG, "DVP camera stopped\n");
	}
	return 0;
}

static int ReversingDisplayInit(Request *msg)
{
	HsvcReverseDisInitArgs *args = (HsvcReverseDisInitArgs *)msg->data;
	Flip.dis_layer = (HsvcDisLayer)args->dis_layer;
	// printf("\n args->rotate = %d  args->mirror = %d args->dis_layer = %d  g_car_reverse_info.rotate = %d \n",args->rotate,args->mirror,args->dis_layer,g_car_reverse_info.rotate);
	if (g_car_reverse_info.rotate == ReverseRotate_270) {
		if ((args->rotate == 0) && (args->mirror == 0)) //不旋转  不镜像
		{
			Flip.rotate = ROTATE_TYPE_180;
			Flip.mirror = MIRROR_TYPE_LEFTRIGHT;
		} else if ((args->rotate == 1) && (args->mirror == 0)) { //旋转  不镜像
			Flip.rotate = ROTATE_TYPE_270;
			Flip.mirror = MIRROR_TYPE_LEFTRIGHT;
		} else if ((args->rotate == 0) && (args->mirror == 2)) //不旋转  左右镜像
		{
			Flip.rotate = ROTATE_TYPE_0;
			Flip.mirror = MIRROR_TYPE_NONE;
		} else if ((args->rotate == 1) && (args->mirror == 2)) { //旋转  左右镜像
			Flip.rotate = ROTATE_TYPE_270;
			Flip.mirror = MIRROR_TYPE_NONE;
		} else if ((args->rotate == 0) && (args->mirror == 1)) //不旋转  上下镜像
		{
			Flip.rotate = ROTATE_TYPE_180;
			Flip.mirror = MIRROR_TYPE_NONE;
		} else if ((args->rotate == 1) && (args->mirror == 1)) { //旋转  上下镜像
			Flip.rotate = ROTATE_TYPE_90;
			Flip.mirror = MIRROR_TYPE_NONE;
		} else if ((args->rotate == 0) && (args->mirror == 3)) //不旋转  上下左右镜像
		{
			Flip.rotate = ROTATE_TYPE_0;
			Flip.mirror = MIRROR_TYPE_LEFTRIGHT;
		} else if ((args->rotate == 1) && (args->mirror == 3)) { //旋转  上下左右镜像
			Flip.rotate = ROTATE_TYPE_90;
			Flip.mirror = MIRROR_TYPE_LEFTRIGHT;
		}
	} else {
		if ((args->rotate == 0) && (args->mirror == 0)) //不旋转  不镜像   ok  01
		{
			Flip.rotate = ROTATE_TYPE_0;
			Flip.mirror = MIRROR_TYPE_LEFTRIGHT;
		} else if ((args->rotate == 1) && (args->mirror == 0)) { //旋转  不镜像  ok  11
			Flip.rotate = ROTATE_TYPE_90;
			Flip.mirror = MIRROR_TYPE_LEFTRIGHT;
		} else if ((args->rotate == 0) && (args->mirror == 2)) //不旋转  左右镜像  ok  00
		{
			Flip.rotate = ROTATE_TYPE_0;
			Flip.mirror = MIRROR_TYPE_NONE;
		} else if ((args->rotate == 1) && (args->mirror == 2)) { //旋转  左右镜像   ok
			Flip.rotate = ROTATE_TYPE_270;
			Flip.mirror = MIRROR_TYPE_NONE;
		} else if ((args->rotate == 0) && (args->mirror == 1)) //不旋转  上下镜像   ok
		{
			Flip.rotate = ROTATE_TYPE_180;
			Flip.mirror = MIRROR_TYPE_NONE;
		} else if ((args->rotate == 1) && (args->mirror == 1)) { //旋转  上下镜像   ok
			Flip.rotate = ROTATE_TYPE_90;
			Flip.mirror = MIRROR_TYPE_NONE;
		} else if ((args->rotate == 0) && (args->mirror == 3)) //不旋转  上下左右镜像  ok
		{
			Flip.rotate = ROTATE_TYPE_180;
			Flip.mirror = MIRROR_TYPE_LEFTRIGHT;
		} else if ((args->rotate == 1) && (args->mirror == 3)) { //旋转  上下左右镜像
			Flip.rotate = ROTATE_TYPE_270;
			Flip.mirror = MIRROR_TYPE_LEFTRIGHT;
		}
	}
	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_REVERSE_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	/* add hsvc bt topic , other hsvc need subscribe topic
     * bt connect / discon Publish by this topic */
	// Topic topic = TOPIC_HSVC_REVERSE_NOTIFY;
	car_reverse_init();
	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int ret = -1;
	switch (msg->msgId) {
	case HSVC_REVERSE_MSG_START: {
		if (g_car_reverse_info.preview == 0) {
			/* start car_reverse preview */
			ret = car_camera_start();
			if (ret <= 0) {
				hsvc_log(HSVC_LL_ERROR, " car_reverse_start failed %d\n", ret);
			}
		}
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_REVERSE_MSG_STOP: {
		if (g_normal_cvbs_switch || g_car_reverse_info.preview == 1) {
			ret = car_camera_stop();
		}
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_REVERSE_MSG_PREPARE: {
		ret = car_camera_prepare();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_REVERSE_MSG_SET_NORMAL_CVBS_SWITCH: {
		g_normal_cvbs_switch = (bool)msg->data;
		ret = 0;
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_REVERSE_MSG_INQUIRY_PREVIEW: {
		pthread_mutex_lock(&Reverse_mutex);
		char preview_state = g_car_reverse_info.preview;
		pthread_mutex_unlock(&Reverse_mutex);

		Response response = { .data = (void *)preview_state, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_REVERSE_MSG_DETECT: {
		pthread_mutex_lock(&Reverse_mutex);
		char detect_state = g_car_reverse_info.detect;
		pthread_mutex_unlock(&Reverse_mutex);

		Response response = { .data = (void *)detect_state, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAY_DISPLAY: {
		ret = ReversingDisplayInit(msg);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_REVERSE_MSG_SET_POWER_ON: {
		ret = car_reverse_power_on();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_REVERSE_MSG_SET_POWER_OFF: {
		ret = car_reverse_power_off();
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_REVERSE_MSG_GET_CAMERA_IS_OUTPUT: {
		char is_output = ReverseGetCameraIsOutput() ? 1 : 0;
		Response response = { .data = (void *)is_output, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_REVERSE_MSG_READY: {
		g_car_reverse_info.service_ready = 1;
		ret = 0;
		Response response = { .data = (void *)ret, .len = 0 };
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

static Service g_ReverseService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_ReverseService);
	hsvc_log(HSVC_LL_NOTICE, "Register reversing Service");
}

SYSEX_SERVICE_INIT(Init);
