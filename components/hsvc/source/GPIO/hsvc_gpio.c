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

#include <hsvc_gpio.h>
#include <hcuapi/gpio.h>

#include <nuttx/wqueue.h>

typedef struct {
	struct list_head list;
	int pinpad;
	int refs;
} HsvcGpioActive;
HsvcGpioActive irq_list;

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_GPIO_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	INIT_LIST_HEAD(&irq_list.list);
	Topic topic = TOPIC_HSVC_GPIO_NOTIFY;
	SAMGR_AddTopic(&topic);

	return true;
}

static void HsvcGpioWork(void *param)
{
	Topic topic = TOPIC_HSVC_GPIO_NOTIFY;
	SAMGR_Publish(&topic, (uint8_t *)&param, sizeof(int));
}

static struct work_s work;
static void HsvcGpioCallBack(uint32_t param) 
{
	printf("abc\n");
	work_queue(HPWORK, &work, HsvcGpioWork, (void *)param, 0);
}

static void HsvcConfigGpio(HsvcGpioConfigReq *req)
{
	gpio_configure(req->pinpad, req->dir);

	if (req->dir == HSVC_GPIO_DIR_OUTPUT)
		gpio_set_output(req->pinpad, req->value);
}

static void HsvcConfigIrq(HsvcGpioConfigIrqReq *req)
{
	HsvcGpioActive *t_list;
	bool irq_req_f = false;

	list_for_each_entry (t_list, &irq_list.list, list) {
		if (req->pinpad == t_list->pinpad) {
			t_list->refs++;
			return;
		}
	}

	t_list = (HsvcGpioActive *)malloc(sizeof(HsvcGpioActive));
	t_list->pinpad = req->pinpad;
	list_add_tail(&t_list->list, &irq_list.list);
	gpio_configure(req->pinpad,  HSVC_GPIO_DIR_INPUT | (req->irqType << 4));
	gpio_irq_disable(req->pinpad);
	gpio_irq_request(req->pinpad, HsvcGpioCallBack, req->pinpad);
	gpio_irq_enable(req->pinpad);
	t_list->refs = 0;
}

static void HsvcFree(int pinpad)
{
	HsvcGpioActive *t_list;
	list_for_each_entry (t_list, &irq_list.list, list) {
		if (pinpad == t_list->pinpad) {
			t_list->refs--;
			if (t_list->refs <= 0) {
				gpio_irq_free(t_list->pinpad, t_list->pinpad);
				list_del(&t_list->list);
			}
			break;
		}
	}
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	switch(msg->msgId) {
	case HSVC_GPIO_MSG_CONFIG_GPIO: {
		HsvcConfigGpio((HsvcGpioConfigReq *)msg->data);
		break;
	}
	case HSVC_GPIO_MSG_CONFIG_IRQ: {
		HsvcConfigIrq((HsvcGpioConfigIrqReq *)msg->data);
		break;
	}
	case HSVC_GPIO_MSG_FREE: {
		HsvcFree((int)msg->data);
		break;
	}
	case HSVC_GPIO_MSG_GET_INPUT: {
		Response response = { .data = (void*)gpio_get_input((int)msg->data), .len = 0, };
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

static Service g_gpioService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_gpioService);
	hsvc_log(HSVC_LL_INFO, "Register GPIO Service");
}

SYSEX_SERVICE_INIT(Init);
