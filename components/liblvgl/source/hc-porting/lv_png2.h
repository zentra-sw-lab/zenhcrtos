/**
 * @file lv_png2.h
 *
 */

#ifndef LV_PNG2_H
#define LV_PNG2_H

#ifdef __cplusplus
extern "C" {
#endif
 
#ifndef LV_DRV_NO_CONF
    #ifdef LV_CONF_INCLUDE_SIMPLE
        #include "lv_drv_conf.h"
    #else
        #include "../lv_drv_conf.h"
    #endif
#endif

/*********************
 *      INCLUDES
 *********************/
#include "../../../lv_conf_internal.h"
#if LV_USE_PNG2

/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 * GLOBAL PROTOTYPES
 **********************/

/**
 * Register the PNG2 decoder functions in LVGL
 */
void lv_png2_init(void);

/**********************
 *      MACROS
 **********************/

#endif /*LV_USE_PNG2*/

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /*LV_PNG2_H*/
 