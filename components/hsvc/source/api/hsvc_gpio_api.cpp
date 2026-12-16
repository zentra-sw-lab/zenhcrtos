#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_gpio_api.hpp"

namespace HSVC
{
GpioApi::GpioApi(int pinpad)
{
	this->pinpad = pinpad;
	mIdentity = SAMGR_GetIdentity(HSVC_GPIO_SERVICE, NULL);
}

void GpioApi::SetIrq(int irqType)
{
	HsvcGpioConfigIrqReq *req = (HsvcGpioConfigIrqReq *)::malloc(sizeof(HsvcGpioConfigIrqReq));
	::memset(req, 0, sizeof(HsvcGpioConfigIrqReq));

	req->pinpad = pinpad;
	req->irqType = irqType;

	SimpleRequest(HSVC_GPIO_MSG_CONFIG_IRQ, (void *)req, sizeof(HsvcGpioConfigIrqReq));
}

void GpioApi::FreeIrq(void)
{
	SimpleRequest(HSVC_GPIO_MSG_FREE, (void *)pinpad, 0);
}

void GpioApi::SetInput(void)
{
	HsvcGpioConfigReq *req = (HsvcGpioConfigReq *)::malloc(sizeof(HsvcGpioConfigReq));
	::memset(req, 0, sizeof(HsvcGpioConfigReq));

	req->pinpad = pinpad;
	req->dir = HSVC_GPIO_DIR_INPUT;

	SimpleRequest(HSVC_GPIO_MSG_CONFIG_GPIO, (void *)req, sizeof(HsvcGpioConfigReq));
}

void GpioApi::SetOutput(bool value)
{
	HsvcGpioConfigReq *req = (HsvcGpioConfigReq *)::malloc(sizeof(HsvcGpioConfigReq));
	::memset(req, 0, sizeof(HsvcGpioConfigReq));

	req->pinpad = pinpad;
	req->dir = HSVC_GPIO_DIR_OUTPUT;
	req->value = value;
	
	SimpleRequest(HSVC_GPIO_MSG_CONFIG_GPIO, (void *)req, sizeof(HsvcGpioConfigReq));
}

struct GetInputCallbackResult : CallbackResult {
	bool &value;
	GetInputCallbackResult(bool &value, int ret = -1)
		: value(value)
		, CallbackResult(ret) {}
};

bool GpioApi::GetInput(void)
{
	bool value = 0;
	GetInputCallbackResult result(value);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetInputCallbackResult *>((void *)request->opaque);
		r->value = (int)response->data;
		r->ret = 0;
	};

	SimpleRequest(HSVC_GPIO_MSG_GET_INPUT, handler, result, (void *)pinpad, 0);

	return value;
}
}

#if 0
#include <hcuapi/pinpad.h>
#include <stdio.h>
#include <unistd.h>

static void GpioNotify(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;

	printf("gpio notify, pinpad = %d\n", *((int *)(request->data)));
	return;
}

HSVC::GpioApi *gpio_b19;
static int gpio_test(int argc, char **argv)
{
	HSVC::GpioApi *gpio_b20 = new HSVC::GpioApi(PINPAD_B20);
	gpio_b19 = new HSVC::GpioApi(PINPAD_B19);

	gpio_b19->SetIrq(HSVC_GPIO_IRQ_FALLING);

	Topic topic = TOPIC_HSVC_GPIO_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = GpioNotify};
	SAMGR_SubscribeTopic(&topic, &c1);

	gpio_b20->SetOutput(0);
	sleep(1);
	gpio_b20->SetOutput(1);
	printf("test\n");
	sleep(1);

	return 0;
}

static int gpio_test2(int argc, char **argv)
{
	gpio_b19->FreeIrq();

	return 0;
}


#include <kernel/lib/console.h>
CONSOLE_CMD(gpio_test, NULL, gpio_test, CONSOLE_CMD_MODE_SELF, "hsvc gpio test")
CONSOLE_CMD(gpio_test2, NULL, gpio_test2, CONSOLE_CMD_MODE_SELF, "hsvc gpio test")
#endif
