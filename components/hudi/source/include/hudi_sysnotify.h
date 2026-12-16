/**
* @file
* @brief                hudi sys notify interface.
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#ifndef __HUDI_SYSNOTIFY_H__
#define __HUDI_SYSNOTIFY_H__

#include <hcuapi/common.h>

#include "hudi_com.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*hudi_sysnotify_cb)(unsigned long event_type, void *arg, void *user_data);

/**
* @brief       Register and start events polling
* @param[in]   handle       Handle of the instance
* @param[in]   func         Callback function
* @param[in]   event_type   Event type
* @param[in]   user_data    User data pointer
* @retval      0       Success
* @retval      other   Error
*/
int hudi_sysnotify_event_register(unsigned long event_type, hudi_sysnotify_cb func, void *user_data);

/**
* @brief       Unregister events
* @param[in]   handle       Handle of the instance
* @param[in]   event_type   Event type
* @retval      0            Success
* @retval      other        Error
*/
int hudi_sysnotify_event_unregister(unsigned long event_type, hudi_sysnotify_cb func, void *user_data);

#ifdef __cplusplus
}
#endif

#endif

