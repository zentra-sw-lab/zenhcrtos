/*
 * AXS touchscreen driver.
 *
 * Copyright (c) 2020-2021 AiXieSheng Technology. All rights reserved.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */
#include "axs_core.h"
#if AXS_PROXIMITY_SENSOR_EN
void axs_report_psensor_state(u8 state)
{
	AXS_DEBUG("axs_report_psensor_state:%d",state);
	input_report_abs(g_axs_data->ps_input_dev, ABS_DISTANCE, (state == 1) ? 0 : 1);
	input_mt_sync(g_axs_data->ps_input_dev);
	input_sync(g_axs_data->ps_input_dev);
	if(state == 1)
	{
		axs_release_all_finger();
	}
}

int axs_read_psensor_enable(u8 *pEnable)
{
    u8 cmd_type[1] = {AXS_REG_PSENSOR};
    return axs_read_regs(cmd_type, 1, pEnable, 1);
}
int axs_write_psensor_enable(u8 enable)
{
    u8 cmd_type[2] = {AXS_REG_PSENSOR,enable};
    return axs_write_buf(cmd_type, 2);
}
#endif


