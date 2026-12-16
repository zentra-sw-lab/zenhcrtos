#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class HdmiTxApi : public BaseApi {
public:
	HdmiTxApi();
	~HdmiTxApi() = default;

	int SetTvMode(HsvcHdmiTxTvMode tvMode);

	//Get TV mode from property
};

}  // namespace HSVC
