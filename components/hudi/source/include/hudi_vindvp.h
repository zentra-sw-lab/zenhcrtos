/**
* @file
* @brief                hudi vin dvp interface.
* @par Copyright(c);:    Hichip Semiconductor (c); 2024
*/

#ifndef __HUDI_VINDVP_H__
#define __HUDI_VINDVP_H__
#include <stdint.h>

#include "hudi_com.h"
#include <hcuapi/viddec.h>
#include <hcuapi/vindvp.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
* @brief       Open a dvp instance
* @param[out]  handle  Output the handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_vin_dvp_open(hudi_handle *handle);

/**
* @brief       Close a dvp instance
* @param[out]  handle  Output the handle of the instance
* @retval      0       Success
* @retval      other   Error
*/
int hudi_vin_dvp_close(hudi_handle handle);

/**
* @brief       Start vin_dvp
* @param[in]   handle       Handle of the instance
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_start(hudi_handle handle);

/**
* @brief       Stop vin_dvp
* @param[in]   handle       Handle of the instance
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_stop(hudi_handle handle);

/**
* @brief       Enable vin_dvp
* @param[in]   handle       Handle of the instance
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_enable(hudi_handle handle);

/**
* @brief       Disable vin_dvp
* @param[in]   handle       Handle of the instance
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_disable(hudi_handle handle);

/**
* @brief       Set video stop mode
* @param[in]   handle       Handle of the instance
* @param[in]   stop_mode    Stop mode
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_video_stop_mode(hudi_handle handle, int stop_mode);

/**
* @brief       Set video data path
* @param[in]   handle       Handle of the instance
* @param[in]   path         Data path
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_video_data_path(hudi_handle handle, vindvp_video_data_path_e path);

/**
* @brief       Set rotate mode
* @param[in]   handle       Handle of the instance
* @param[in]   type         Rotate type
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_rotate_mode(hudi_handle handle, rotate_type_e type);

/**
* @brief       Set mirror mode
* @param[in]   handle       Handle of the instance
* @param[in]   type         Mirror type
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_mirror_mode(hudi_handle handle, mirror_type_e type);

/**
* @brief       Set kshm access info
* @param[in]   handle       Handle of the instance
* @param[in]   video_hld    Kshm access info
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_get_kshm_access(hudi_handle handle, struct kshm_info *video_hld);

/**
* @brief       Set combine mode
* @param[in]   handle       Handle of the instance
* @param[in]   mode         Combine mode
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_combine_mode(hudi_handle handle, vindvp_combined_mode_e mode);

/**
* @brief       Set combine region freeze
* @param[in]   handle       Handle of the instance
* @param[in]   arg          Combine region freeze cfg
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_combine_region_freeze(hudi_handle handle, combine_region_freeze_cfg_t * arg);

/**
* @brief       Capture one picture
* @param[in]   handle       Handle of the instance
* @param[in]   mode         Capture mode
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_capture_one_picture(hudi_handle handle, vindvp_combined_capture_mode_e mode);

/**
* @brief       Set ext dev input port num
* @param[in]   handle       Handle of the instance
* @param[in]   port_num     Port num
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_ext_dev_input_port_num(hudi_handle handle, unsigned int port_num);

/**
* @brief       Set display layer
* @param[in]   handle       Handle of the instance
* @param[in]   layer        Display layer
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_display_layer(hudi_handle handle, dis_layer_e layer);

/**
* @brief       Set background color
* @param[in]   handle       Handle of the instance
* @param[in]   bg_color     Background color
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_bg_color(hudi_handle handle, vindvp_bg_color_e bg_color);

/**
* @brief       Get video info
* @param[in]   handle       Handle of the instance
* @param[out]  info         Video info
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_get_video_info(hudi_handle handle, struct vindvp_video_info *info);

/**
* @brief       Set mmap address
* @param[in]   handle       Handle of the instance
* @param[in]   addr         Mmap address
* @param[in]   length       Mmap size
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_mmap(hudi_handle handle, void **addr, unsigned int size);

/**
* @brief       Set swisp enable
* @param[in]   handle       Handle of the instance
* @param[in]   enable       Enable or not
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_swisp_enable(hudi_handle handle, int enable);

/**
* @brief       Set yuv buffer capture format
* @param[in]   handle       Handle of the instance
* @param[in]   format       Yuv buffer capture format
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_yuv_buf_capture_format(hudi_handle handle, vindvp_yuv_buf_capture_format_e format);

/**
* @brief       Set yuv buffer capture rotate mode
* @param[in]   handle       Handle of the instance
* @param[in]   mode         Yuv buffer capture rotate mode
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_yuv_buf_capture_rotate_mode(hudi_handle handle, int mode);

/**
* @brief       Set kshm setting
* @param[in]   handle       Handle of the instance
* @param[in]   setting      Kshm setting
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_kshm(hudi_handle handle, struct vindvp_to_kshm_setting setting);

/**
* @brief       Set ext dev
* @param[in]   handle       Handle of the instance
* @param[in]   dev_index    Dev index
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_ext_dev(hudi_handle handle, unsigned int dev_index);

/**
* @brief       Set display info
* @param[in]   handle       Handle of the instance
* @param[in]   info         Display info
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_display_info(hudi_handle handle, struct vindvp_to_display_info *info);

/**
* @brief       Set display rect
* @param[in]   handle       Handle of the instance
* @param[in]   rect         Display rect
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_display_rect(hudi_handle handle, struct vdec_dis_rect *rect);

/**
* @brief       Set pbp mode
* @param[in]   handle       Handle of the instance
* @param[in]   mode         Pbp mode
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_pbp_mode(hudi_handle handle, video_pbp_mode_e mode);

/**
* @brief       Set enhance
* @param[in]   handle       Handle of the instance
* @param[in]   arg          Enhance
* @retval      0            Success
* @retval      other        Error
*/
int hudi_vin_dvp_set_enhance(hudi_handle handle, dvp_enhance_t * arg);

#ifdef __cplusplus
}
#endif

#endif
