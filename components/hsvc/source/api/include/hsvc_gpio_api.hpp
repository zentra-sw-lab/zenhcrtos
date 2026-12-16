#pragma once
#include "hsvc_api.hpp"

namespace HSVC {
class GpioApi : public BaseApi {
public:
	GpioApi(int pinpad);
	~GpioApi() = default;

	void SetIrq(int irqType);
	void FreeIrq(void);
	void SetInput(void);
	void SetOutput(bool value);
	bool GetInput(void);

private:
	int pinpad;
};
}
