#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class UartApi : public BaseApi {
public:
	UartApi(void);
	UartApi(HsvcUartId id);
	~UartApi() = default;

	int Open(void);
	int Open(HsvcUartId id);
	int Close(void);
	int Write(char *buf, int len);
	int Read(char *buf, int len);

private:
	HsvcUartId id;
};

} // namespace UART
