/**
 * @file lv_hc_png.h
 *
 */

#ifndef LV_HC_PNG_H
#define LV_HC_PNG_H

#ifdef __cplusplus
extern "C" {
#endif
 
/*********************
 *      INCLUDES
 *********************/
#include "../src/lv_conf_internal.h"
#if LV_HC_USE_LIBPNG2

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
void lv_hc_png_init(void);

/**********************
 *      MACROS
 **********************/

#endif /*LV_HC_USE_LIBPNG2*/

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /*LV_HC_PNG_H*/
 
