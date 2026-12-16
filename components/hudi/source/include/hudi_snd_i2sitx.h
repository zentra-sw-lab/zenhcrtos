/**
* @file
* @brief                hudi sound in driver interface.
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#ifndef __HUDI_SND_I2SITX_H__
#define __HUDI_SND_I2SITX_H__

#include <stdint.h>
#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/audsink.h>
#include <hcuapi/snd.h>
#include <hcuapi/codec_id.h>
#include <hcuapi/avsync.h>
#include <hcuapi/kshm.h>

#include "hudi_com.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
* @brief       Open an hudi sound i2sitx module instance
* @param[out]  handle  Output the handle of the instance
* @param[in]   func    Event notifier callback function
* @retval      0       Success
* @retval      other   Error
*/
int hudi_snd_i2sitx_open(hudi_handle *handle);

/**
* @brief       Close an hudi sound i2sitx module instance
* @param[in]   handle  Handle of the instance to be closed
* @retval      0       Success
* @retval      other   Error
*/
int hudi_snd_i2sitx_close(hudi_handle handle);

/**
* @brief       Start sound i2sitx
* @param[in]   handle  Handle of the instance
* @param[in]   config  Sound configuration
* @retval      0       Success
* @retval      other   Error
*/
int hudi_snd_i2sitx_start(hudi_handle handle, struct snd_pcm_params *config);

/**
* @brief       Feed frame packet into sound
* @param[in]   handle  Handle of the instance
* @param[in]   config  Sound xfer
* @retval      0       Success
* @retval      other   Error
*/
int hudi_snd_i2sitx_feed(hudi_handle handle, struct snd_xfer *pkt);

/**
* @brief       Set the sound i2sitx volume
* @param[in]   handle  Handle of the instance
* @param[in]   volume  Volume value
* @retval      0       Success
* @retval      other   Error
*/
int hudi_snd_i2sitx_volume_set(hudi_handle handle, unsigned char volume);

/**
* @brief       Get the delay
* @param[in]   handle  Handle of the instance
* @param[out]  volume  Out data pointer
* @retval      0       Success
* @retval      other   Error
*/
int hudi_snd_i2sitx_delay_get(hudi_handle handle, int *delay);

#ifdef __cplusplus
}
#endif

#endif
