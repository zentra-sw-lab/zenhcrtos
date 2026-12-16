#include <stdint.h>
#include <hudi/hudi_io.h>
#include "hsvc_com_inner.h"

#define CHIP_SYS_IO	  0xb8800000

/**
 * @brief Get chip ID
 * @return Chip ID (HSVC_CHIP_ID_HC15XX, HSVC_CHIP_ID_HC16XX, HSVC_CHIP_ID_HC17XX)
 */
HsvcChipId HsvcGetChipId(void)
{
	static volatile uint32_t chipId = 0;

	if (chipId)
		return chipId;

	chipId = REG32_GET_FIELD2((uint32_t)CHIP_SYS_IO + 0x0, 24, 8);
	switch (chipId) {
		case 0x15:
			chipId = HSVC_CHIP_ID_HC15XX;
			break;
		case 0x16:
			chipId = HSVC_CHIP_ID_HC16XX;
			break;
		case 0x17:
			chipId = HSVC_CHIP_ID_HC17XX;
			break;
		default:
			chipId = HSVC_CHIP_ID_HC15XX;
			break;
	}

	return (HsvcChipId)chipId;
}
