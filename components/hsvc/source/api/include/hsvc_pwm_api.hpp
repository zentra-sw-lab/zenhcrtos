#pragma once
#include "hsvc_api.hpp"

// #define HSVC_REVERSE_SERVICE "REVERSE"

namespace HSVC
{

class PwmApi : public BaseApi {
    public:
	PwmApi();
	~PwmApi() = default;

	int SetVcom(uint32 vcom_level);
};

} // namespace HSVC