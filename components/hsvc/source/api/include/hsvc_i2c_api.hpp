#pragma once
#include "hsvc_api.hpp"
namespace HSVC {
class I2cApi : public BaseApi {
public:
	I2cApi(void);
	I2cApi(HsvcI2cId id);
	~I2cApi() = default;

	int Open(void);
	int Open(HsvcI2cId id);
	int Close(void);

	struct I2cTransferData{
		int msgc;
		struct {
			uint16_t addr;              /* Slave address (7- or 10-bit) */
			uint16_t flags;             /* See I2C_M_* definitions */
			ssize_t length;             /* Length of the buffer in bytes */
			uint8_t *buffer;            /* Buffer to be transferred */
		} msgv[3];
	};
	int Transfer(I2cTransferData &data);

private:
	HsvcI2cId id;

};
}
