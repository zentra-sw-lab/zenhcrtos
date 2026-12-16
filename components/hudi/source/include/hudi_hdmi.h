/**
* @file
* @brief                hudi hdmi interface.
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#ifndef __HUDI_HDMI_H__
#define __HUDI_HDMI_H__

#include <hcuapi/common.h>
#include <hcuapi/hdmi_tx.h>

#include "hudi_com.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
* @brief       Open a hudi hdmi module instance
* @param[out]  handle  Output the handle of the instance
* @param[in]   config  Decode parameters
* @retval      0       Success
* @retval      other   Error
*/
int hudi_hdmi_open(hudi_handle *handle);

/**
* @brief       Close a hudi hdmi module instance
* @param[in]   handle  Handle of the instance to be closed
* @retval      0       Success
* @retval      other   Error
*/
int hudi_hdmi_close(hudi_handle handle);

/**
* @brief       Get hdmi edid tvsys
* @param[in]   handle           Handle of the instance
* @param[in]   tvsys_info       Out data pointer
* @retval      0                Success
* @retval      other            Error
*/
int hudi_hdmi_edid_tvsys_get(hudi_handle handle, tvsys_e *tvsys_info);

/**
* @brief       Get hdmi edid info
* @param[in]   handle           Handle of the instance
* @param[in]   edid_info        Out data pointer
* @retval      0                Success
* @retval      other            Error
*/
int hudi_hdmi_edid_info_get(hudi_handle handle, hdmi_edidinfo_t *edid_info);

#ifdef __cplusplus
}
#endif

#endif

