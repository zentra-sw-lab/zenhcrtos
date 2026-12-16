/**
* @file
* @brief                hudi display engine interface.
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#ifndef __HUDI_DISPLAY_H__
#define __HUDI_DISPLAY_H__

#include <stddef.h>
#include <stdint.h>
#include <hcuapi/common.h>
#include <hcuapi/dis.h>

#include "hudi_com.h"

typedef struct {
    dis_type_e distype;
    uint8_t *data;
    size_t size;
} hudi_pq_blob_cfg;

#ifdef __cplusplus
extern "C" {
#endif

/**
* @brief       Open a hudi display engine module instance
* @param[out]  handle  Output the handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_display_open(hudi_handle *handle);

/**
* @brief       Close a hudi display engine module instance
* @param[in]   handle  Handle of the instance to be closed
* @retval      0       Success
* @retval      other   Error
*/
int hudi_display_close(hudi_handle handle);

/**
* @brief       Set display aspect mode
* @param[in]   handle       Handle of the instance
* @param[in]   aspect_args  Aspect arguments
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_aspect_set(hudi_handle handle, dis_aspect_mode_t *aspect_args);

/**
* @brief       Set display zoom
* @param[in]   handle       Handle of the instance
* @param[in]   zoom_args    Zoom arguments
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_zoom_set(hudi_handle handle, dis_zoom_t *zoom_args);

/**
* @brief       Backup picture of display
* @param[in]   handle       Handle of the instance
* @param[in]   dis_type     Display type
* @param[in]   layer        Display layer
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_pic_backup(hudi_handle handle, dis_type_e dis_type, dis_layer_e layer);

/**
* @brief       Free backup picture
* @param[in]   handle       Handle of the instance
* @param[in]   dis_type     Display type
* @param[in]   layer        Display layer
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_pic_free(hudi_handle handle, dis_type_e dis_type, dis_layer_e layer);

/**
* @brief       Get display screen info
* @param[in]   handle       Handle of the instance
* @param[in]   distype      Display type
* @param[out]  screen_info  Out data pointer
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_screen_info_get(hudi_handle handle, dis_type_e distype, dis_area_t *screen_info);

/**
* @brief       Set display cutoff
* @param[in]   handle       Handle of the instance
* @param[in]   distype      Display type
* @param[in]   cutoff       cutoff scale ratio
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_cutoff_set(hudi_handle handle, dis_type_e distype, uint32_t cutoff);

/**
* @brief       Set display lcd param
* @param[in]   handle       Handle of the instance
* @param[in]   rgb_param    set Display type and rgb timing param
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_lcd_param_set(hudi_handle handle, dis_rgb_param_t *rgb_param);

/**
* @brief       Set display single output
* @param[in]   handle       Handle of the instance
* @param[in]   distype      Display type
* @param[in]   enable       1--enable, 0--disable
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_single_output_set(hudi_handle handle, dis_type_e distype, unsigned int enable);

/**
* @brief       Set display single output
* @param[in]   handle           Handle of the instance
* @param[in]   distype          Display type
* @param[in]   bg_color_param   set ycbcr
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_bg_color_set(hudi_handle handle, dis_type_e distype, dis_bg_color_t *bg_color_param);

/**
* @brief       Get display area info
* @param[in]   handle       Handle of the instance
* @param[in]   distype      Display type
* @param[out]  area_info    Out data pointer
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_area_info_get(hudi_handle handle, dis_type_e distype, dis_area_t *area_info);

/**
* @brief       Get display picture area
* @param[in]   handle           Handle of the instance
* @param[in]   distype          Display type
* @param[out]  picture_area     Out data pointer
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_picture_area_get(hudi_handle handle, dis_type_e distype, dis_area_t *picture_area);

/**
* @brief       Get display info
* @param[in]   handle       Handle of the instance
* @param[in]   distype      Display type
* @param[in]   layer        Layer type
* @param[out]  dis_info     Out data pointer
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_info_get(hudi_handle handle, dis_type_e distype, dis_layer_e layer, dis_display_info_t *dis_info);

/**
* @brief       Set display info
* @param[in]   handle       Handle of the instance
* @param[in]   dis_info     dispaly info
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_info_set(hudi_handle handle, dis_display_info_t *dis_info);

/**
* @brief       Set display dynamic enhance onoff
* @param[in]   handle   Handle of the instance
* @param[in]   distype  Set the value of dis_type_e
* @param[in]   on       1--on, 0--off
* @retval      0        Success
* @retval      other    Error
*/
int hudi_display_dynamic_enhance_set(hudi_handle handle, dis_type_e distype, unsigned int on);

/**
* @brief       Set display layer blend order
* @param[in]   handle       Handle of the instance
* @param[in]   layer_args   layer order arguments
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_layer_order_set(hudi_handle handle, dis_layer_blend_order_t *layer_args);

/**
* @brief       Set display video enhance
* @param[in]   handle           Handle of the instance
* @param[in]   enhance_args     Enhance arguments
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_enhance_set(hudi_handle handle, dis_video_enhance_t *enhance_args);

/**
* @brief       Set display video enhance enable
* @param[in]   handle           Handle of the instance
* @param[in]   distype          Set the value of dis_type_e
* @param[in]   enable           1--enable, 0--disable
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_enhance_enable_set(hudi_handle handle, dis_type_e distype, unsigned int enable);

/**
* @brief       Set hdmi output pixel format
* @param[in]   handle           Handle of the instance
* @param[in]   distype          Set the value of dis_type_e
* @param[in]   pixfmt           Set pixel format
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_hdmi_output_pixfmt_set(hudi_handle handle, dis_type_e distype, enum HC_PIXELFORMAT pixfmt);

/**
* @brief       Set display video vscreen detect
* @param[in]   distype  Set the value of dis_type_e
* @param[in]   layer    Set the value of dis_layer_e
* @param[in]   on       1--on, 0--off
* @retval      0        Success
* @retval      other    Error
*/
int hudi_display_vscreen_detect_set(hudi_handle handle, dis_type_e distype, dis_layer_e layer, unsigned char on);

/**
* @brief       Change display palymode
* @param[in]   distype      Set the value of dis_type_e
* @param[in]   playmode     Set the value of dis_playmode_e
* @retval      0        	Success
* @retval      other    	Error
*/
int hudi_display_playmode_change(hudi_handle handle, dis_type_e distype, enum DIS_PLAYMODE playmode);

/**
* @brief       Set rotate info when pause
* @param[in]   rotate_info  Set the value of dis_rotate_t
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_rotate_set(hudi_handle handle, dis_rotate_t *rotate_info);

/**
* @brief       Set display suspend
* @param[in]   handle       Handle of the instance
* @param[in]   distype      hudi_display_type_e distype
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_suspend(hudi_handle handle, dis_type_e distype);

/**
* @brief       Set display resume
* @param[in]   handle       Handle of the instance
* @param[in]   distype      hudi_display_type_e distype
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_resume(hudi_handle handle, dis_type_e distype);

/**
* @brief       Set display dynamic enhance user scenes
* @param[in]   handle       Handle of the instance
* @param[in]   sc           Set the value of dis_dyn_enh_user_scenes_t
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_denh_user_scenes_set(hudi_handle handle, dis_dyn_enh_user_scenes_t *sc);

/**
* @brief       Set display dynamic enhance restart
* @param[in]   handle       Handle of the instance
* @param[in]   distype      hudi_display_type_e distype
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_denh_restart_set(hudi_handle handle, dis_type_e distype);

/**
* @brief       Get display dynamic enhance on or off
* @param[in]   handle               Handle of the instance
* @param[in]   distype              hudi_display_type_e distype
* @param[out]  dyn_enh_onoff_info   get on or off
* @retval      0                    Success
* @retval      other                Error
*/
int hudi_display_dyn_enh_onoff_get(hudi_handle handle, dis_type_e distype, dis_dyn_enh_onoff_t *dyn_enh_onoff_info);

/**
* @brief       Get display curren device type
* @param[in]   handle     Handle of the instance
* @param[out]  dev_type   get dis_dev_type
* @retval      0          Success
* @retval      other      Error
*/
int hudi_display_cur_dev_type_get(hudi_handle handle, enum DIS_DEV_TYPE *dev_type);

/**
* @brief       Get display blend layer order
* @param[in]   handle                   Handle of the instance
* @param[out]  layer_blend_order_info   get dis_layer_blend_order_t
* @retval      0                        Success
* @retval      other                    Error
*/
int hudi_display_layer_order_get(hudi_handle handle, dis_layer_blend_order_t *layer_blend_order_info);

/**
* @brief       Set display cvbs source layer
* @param[in]   handle                   Handle of the instance
* @param[in]   layer_grade              Layer must be <= 3, the LAYERS equal-and-less than the specific layer will be displayed
* @retval      0                        Success
* @retval      other                    Error
*/
int hudi_display_cvbs_source_layer_set(hudi_handle handle, unsigned int layer_grade);

/**
* @brief       Set display global alpha
* @param[in]   handle                   Handle of the instance
* @param[in]   alpha_param              set dis_alpha_param_t
* @retval      0                        Success
* @retval      other                    Error
*/
int hudi_display_global_alpha_set(hudi_handle handle, dis_alpha_param_t *alpha_param);

/**
* @brief       Get display destination rectangle of keystone
* @param[in]   handle                   Handle of the instance
* @param[in]   distype                  hudi_display_type_e distype
* @param[out]  keystone_rect            set dis_keystone_rect_t
* @retval      0                        Success
* @retval      other                    Error
*/
int hudi_display_dst_rect_of_keystone_get(hudi_handle handle, dis_type_e distype, dis_keystone_rect_t *keystone_rect);

/**
* @brief       Set display on or off
* @param[in]   handle           Handle of the instance
* @param[in]   distype          Set the value of dis_type_e
* @param[in]   layer            Set the value of dis_layer_e
* @param[in]   on               1--on, 0--off
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_onoff_set(hudi_handle handle, dis_type_e distype, dis_layer_e layer, unsigned int on);

/**
* @brief       Set display automatic on or off
* @param[in]   handle           Handle of the instance
* @param[in]   distype          Display type
* @param[in]   enable           1--enable, 0--disable
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_auto_onoff_set(hudi_handle handle, dis_type_e distype, unsigned int enable);

/**
* @brief       Get display keystone info
* @param[in]   handle           Handle of the instance
* @param[in]   distype          Display type
* @param[out]  keystone_info    Out data pointer
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_keystone_get(hudi_handle handle, dis_type_e distype, dis_keystone_param_t *keystone_info);

/**
* @brief       Set display keystone info
* @param[in]   handle           Handle of the instance
* @param[in]   distype          Display type
* @param[in]   keystone_args    Keystone arguments
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_keystone_set(hudi_handle handle, dis_type_e distype, dis_keystone_param_t *keystone_args);

/**
* @brief       Set display 4-point keystone correction for H17xx serials
* @param[in]   handle       Handle of the instance
* @param[in]   keystone_4p_param  4-point keystone parameters
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_keystone_4p_set(hudi_handle handle, dis_4p_keystone_info_t *keystone_4p_param);

/**
* @brief       Set display angle-based keystone correction for H17xx serials
* @param[in]   handle       Handle of the instance
* @param[in]   keystone_angle_param  Angle keystone parameters
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_keystone_angle_set(hudi_handle handle, dis_4p_keystone_info_t *keystone_angle_param);

/**
* @brief       Get display 4-point keystone correction info for H17xx serials
* @param[in]   handle       Handle of the instance
* @param[out]  keystone_4p_info  4-point keystone info output
* @retval      0            Success
* @retval      other        Error
*/
int hudi_display_keystone_4p_get(hudi_handle handle, dis_4p_keystone_info_t *keystone_4p_info);

/**
* @brief       Get display tvsys
* @param[in]   handle           Handle of the instance
* @param[in]   tvsys_info       Out data pointer
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_tvsys_get(hudi_handle handle, dis_tvsys_t *tvsys_info);

/**
* @brief       Set display tvsys
* @param[in]   handle           Handle of the instance
* @param[in]   tvsys_args       Tvsys arguments
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_tvsys_set(hudi_handle handle, dis_tvsys_t *tvsys_args);

/**
* @brief       Register display dac module
* @param[in]   handle           Handle of the instance
* @param[in]   dac_args         Dac arguments
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_dac_register(hudi_handle handle, dis_dac_param_t *dac_args);

/**
* @brief       Unregister display dac module
* @param[in]   handle           Handle of the instance
* @param[in]   dac_args         Dac arguments
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_dac_unregister(hudi_handle handle, dis_dac_param_t *dac_args);

/**
* @brief       Set display pq blob for H17xx serials
* @param[in]   handle           Handle of the instance
* @param[in]   blob_cfg         PQ blob config arguments
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_pq_blob_set(hudi_handle handle, hudi_pq_blob_cfg *blob_cfg);

/**
* @brief       Set display sharpness index for H17xx serials
* @param[in]   handle           Handle of the instance
* @param[in]   sharpness_index  Sharpness index arguments
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_sharpness_index_set(hudi_handle handle, dis_pq_sharpness_index_t *sharpness_index);

/**
* @brief       Set display color temperature index for H17xx serials
* @param[in]   handle            Handle of the instance
* @param[in]   color_temp_index  Color temperature index arguments
* @retval      0                 Success
* @retval      other             Error
*/
int hudi_display_color_temp_index_set(hudi_handle handle, dis_pq_color_temp_index_t *color_temp_index);

/**
* @brief       Get display sharpness count for H17xx serials
* @param[in]   handle           Handle of the instance
* @param[out]  sharpness_count  Sharpness count arguments
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_sharpness_count_get(hudi_handle handle, dis_pq_sharpness_count_t *sharpness_count);

/**
* @brief       Get display color temperature count for H17xx serials
* @param[in]   handle             Handle of the instance
* @param[out]  color_temp_count   Color temperature count arguments
* @retval      0                  Success
* @retval      other              Error
*/
int hudi_display_color_temp_count_get(hudi_handle handle, dis_pq_color_temp_count_t *color_temp_count);

/** 
* @brief       Set display grm matrix for H17xx serials
* @param[in]   handle           Handle of the instance
* @param[in]   grm_cfg          Grm config arguments
* @retval      0                Success
* @retval      other            Error
*/
int hudi_display_grm_cfg_set(hudi_handle handle, struct dis_dev_grm3_config *grm_cfg);

#ifdef __cplusplus
}
#endif

#endif
