/**
* @file
* @brief                hudi display engine interface
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <stdint.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_list.h>
#include <hudi_display.h>

#include "hudi_display_inter.h"

static pthread_mutex_t g_hudi_display_mutex = PTHREAD_MUTEX_INITIALIZER;

static int _hudi_display_mutex_lock()
{
    pthread_mutex_lock(&g_hudi_display_mutex);

    return 0;
}

static int _hudi_display_mutex_unlock()
{
    pthread_mutex_unlock(&g_hudi_display_mutex);

    return 0;
}

int hudi_display_open(hudi_handle *handle)
{
    hudi_display_instance_t *inst = NULL;

    if (!handle)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    inst = (hudi_display_instance_t *)malloc(sizeof(hudi_display_instance_t));
    memset(inst, 0, sizeof(hudi_display_instance_t));

    inst->fd = open(HUDI_DISPLAY_DEV, O_RDWR);
    if (inst->fd < 0)
    {
        hudi_log(HUDI_LL_ERROR, "Open display fail\n");
        free(inst);
        _hudi_display_mutex_unlock();
        return -1;
    }

    inst->inited = 1;
    *handle = inst;

    _hudi_display_mutex_unlock();

    return 0;
}

int hudi_display_close(hudi_handle handle)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int i;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    close(inst->fd);
    memset(inst, 0, sizeof(hudi_display_instance_t));
    free(inst);

    _hudi_display_mutex_unlock();

    return 0;
}

int hudi_display_aspect_set(hudi_handle handle, dis_aspect_mode_t *aspect_args)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_aspect_mode_t aspect = {0};
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_ASPECT_MODE, aspect_args);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_zoom_set(hudi_handle handle, dis_zoom_t *zoom_args)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ioctl(inst->fd, DIS_SET_ZOOM, zoom_args);

    _hudi_display_mutex_unlock();

    return 0;
}

int hudi_display_pic_backup(hudi_handle handle, dis_type_e dis_type, dis_layer_e layer)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    if (layer == DIS_LAYER_MAIN) {
        ret = ioctl(inst->fd, DIS_BACKUP_MP, dis_type);
    } else if (layer == DIS_LAYER_AUXP) {
        ret = ioctl(inst->fd, DIS_BACKUP_AUXP, dis_type);
    }

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_pic_free(hudi_handle handle, dis_type_e dis_type, dis_layer_e layer)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    if (layer == DIS_LAYER_MAIN) {
        ret = ioctl(inst->fd, DIS_FREE_BACKUP_MP, dis_type);
    } else if (layer == DIS_LAYER_AUXP) {
        ret = ioctl(inst->fd, DIS_FREE_BACKUP_AUXP, dis_type);
    }

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_screen_info_get(hudi_handle handle, dis_type_e distype, dis_area_t *screen_info)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_screen_info_t dis_screen_info = { 0 };
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!screen_info)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    dis_screen_info.distype = distype;
    ret = ioctl(inst->fd, DIS_GET_SCREEN_INFO, &dis_screen_info);

    screen_info->x = dis_screen_info.area.x;
    screen_info->y = dis_screen_info.area.y;
    screen_info->w = dis_screen_info.area.w;
    screen_info->h = dis_screen_info.area.h;

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_cutoff_set(hudi_handle handle, dis_type_e distype, uint32_t cutoff)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;
    dis_cutoff_t dis_cutoff = {0};

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    dis_cutoff.distype = distype;
    dis_cutoff.cutoff = cutoff;

    ret = ioctl(inst->fd, DIS_SET_CUTOFF, &dis_cutoff);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_lcd_param_set(hudi_handle handle, dis_rgb_param_t *rgb_param)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_LCD_PARAM, rgb_param);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_single_output_set(hudi_handle handle, dis_type_e distype, unsigned int enable)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;
    dis_single_output_t single_output = {0};

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    single_output.distype = distype;
    single_output.enable = enable;

    ret = ioctl(inst->fd, DIS_SET_SINGLE_OUTPUT, &single_output);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_bg_color_set(hudi_handle handle, dis_type_e distype, dis_bg_color_t *bg_color_param)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_BG_COLOR, bg_color_param);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_area_info_get(hudi_handle handle, dis_type_e distype, dis_area_t *area_info)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_screen_info_t screen_info = { 0 };
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!area_info)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    screen_info.distype = distype;
    ret = ioctl(inst->fd, DIS_GET_MP_AREA_INFO, &screen_info);

    area_info->x = screen_info.area.x;
    area_info->y = screen_info.area.y;
    area_info->w = screen_info.area.w;
    area_info->h = screen_info.area.h;

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_picture_area_get(hudi_handle handle, dis_type_e distype, dis_area_t *picture_area)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_screen_info_t picture_info = { 0 };
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!picture_area)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    picture_info.distype = distype;
    ret = ioctl(inst->fd, DIS_GET_MIRACAST_PICTURE_ARER, &picture_info);

    picture_area->x = picture_info.area.x;
    picture_area->y = picture_info.area.y;
    picture_area->w = picture_info.area.w;
    picture_area->h = picture_info.area.h;

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_info_get(hudi_handle handle, dis_type_e distype, dis_layer_e layer, dis_display_info_t *dis_info)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!dis_info)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    dis_info->distype = distype;
    if (layer == DIS_LAYER_MAIN) {
        dis_info->info.layer = DIS_PIC_LAYER_MAIN;
    } else if (layer == DIS_LAYER_AUXP) {
        dis_info->info.layer = DIS_PIC_LAYER_AUX;
    } else {
        hudi_log(HUDI_LL_ERROR, "Invalid display layer\n");
        _hudi_display_mutex_unlock();
        return -1;
    }
    ret = ioctl(inst->fd, DIS_GET_DISPLAY_INFO, dis_info);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_info_set(hudi_handle handle, dis_display_info_t *dis_info)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_DISPLAY_INFO, dis_info);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_dynamic_enhance_set(hudi_handle handle, dis_type_e distype, unsigned int on)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    struct dis_dyn_enh_onoff dyn_enh = {0};
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    dyn_enh.distype = distype;
    dyn_enh.onoff = on;

    ret = ioctl(inst->fd, DIS_DENH_SET_ONOFF, &dyn_enh);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_layer_order_set(hudi_handle handle, dis_layer_blend_order_t *layer_args)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_LAYER_ORDER, layer_args);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_enhance_set(hudi_handle handle, dis_video_enhance_t *enhance_args)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_VIDEO_ENHANCE, enhance_args);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_enhance_enable_set(hudi_handle handle, dis_type_e distype, unsigned int enable)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;
    dis_video_enhance_t enhance_args = {0};

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    enhance_args.distype = distype;
    enhance_args.enhance.enable = enable;

    ret = ioctl(inst->fd, DIS_SET_VIDEO_ENHANCE_ENABLE, &enhance_args);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_hdmi_output_pixfmt_set(hudi_handle handle, dis_type_e distype, enum HC_PIXELFORMAT pixfmt)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_hdmi_output_pix_fmt_t pix_fmt = {0};

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    pix_fmt.distype = distype;
    pix_fmt.pixfmt = pixfmt;

    ioctl(inst->fd, DIS_SET_HDMI_OUTPUT_PIXFMT, &pix_fmt);

    _hudi_display_mutex_unlock();

    return 0;
}

int hudi_display_vscreen_detect_set(hudi_handle handle, dis_type_e distype, dis_layer_e layer, unsigned char on)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_miracast_vscreen_detect_param_t vscreen_detect = {0};

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    vscreen_detect.distype = distype;
    vscreen_detect.layer = layer;
    vscreen_detect.on = on;

    ioctl(inst->fd, DIS_SET_MIRACAST_VSRCEEN_DETECT, &vscreen_detect);

    _hudi_display_mutex_unlock();

    return 0;
}

int hudi_display_playmode_change(hudi_handle handle, dis_type_e distype, enum DIS_PLAYMODE playmode)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_play_mode_t play_mode_param = {0};

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    play_mode_param.distype = distype;
    play_mode_param.playmode = playmode;

    ioctl(inst->fd, DIS_PLAYMODE_CHANGE, &play_mode_param);

    _hudi_display_mutex_unlock();

    return 0;
}

int hudi_display_rotate_set(hudi_handle handle, dis_rotate_t *rotate_info)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ioctl(inst->fd, DIS_SET_ROTATE, rotate_info);

    _hudi_display_mutex_unlock();

    return 0;
}

int hudi_display_suspend(hudi_handle handle, dis_type_e distype)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_suspend_resume_t suspend_param = {0};
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    suspend_param.distype = distype;

    ret = ioctl(inst->fd, DIS_SET_SUSPEND, &suspend_param);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_resume(hudi_handle handle, dis_type_e distype)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_suspend_resume_t resume_param = {0};
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    resume_param.distype = distype;

    ret = ioctl(inst->fd, DIS_SET_RESUME, &resume_param);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_denh_user_scenes_set(hudi_handle handle, dis_dyn_enh_user_scenes_t *sc)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_DENH_SET_USER_SCENES, sc);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_denh_restart_set(hudi_handle handle, dis_type_e distype)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_DENH_RESTART, distype);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_dyn_enh_onoff_get(hudi_handle handle, dis_type_e distype, dis_dyn_enh_onoff_t *dyn_enh_onoff_info)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!dyn_enh_onoff_info)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    dyn_enh_onoff_info->distype = distype;

    ret = ioctl(inst->fd, DIS_DENH_GET_ONOFF, dyn_enh_onoff_info);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_cur_dev_type_get(hudi_handle handle, enum DIS_DEV_TYPE *dev_type)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!dev_type)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_GET_CUR_DEV_TYPE, dev_type);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_layer_order_get(hudi_handle handle, dis_layer_blend_order_t *layer_blend_order_info)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_GET_LAYER_ORDER, layer_blend_order_info);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_cvbs_source_layer_set(hudi_handle handle, unsigned int layer_grade)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_CVBS_SOURCE_LAYER, layer_grade);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_global_alpha_set(hudi_handle handle, dis_alpha_param_t *alpha_param)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ioctl(inst->fd, DIS_SET_GLOBAL_ALPHA, alpha_param);

    _hudi_display_mutex_unlock();

    return 0;
}

int hudi_display_dst_rect_of_keystone_get(hudi_handle handle, dis_type_e distype, dis_keystone_rect_t *keystone_rect)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!keystone_rect)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    keystone_rect->distype = distype;
	
    ret = ioctl(inst->fd, DIS_GET_DST_RECT_OF_KEYSTONE, keystone_rect);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_onoff_set(hudi_handle handle, dis_type_e distype, dis_layer_e layer, unsigned int on)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_win_onoff_t onoff_param = {0};
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    onoff_param.distype = distype;
    onoff_param.layer = layer;
    onoff_param.on = on;

    ret = ioctl(inst->fd, DIS_SET_WIN_ONOFF, &onoff_param);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_auto_onoff_set(hudi_handle handle, dis_type_e distype, unsigned int enable)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_win_autoonoff_t auto_onoff_param = {0};
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    auto_onoff_param.distype = distype;
    auto_onoff_param.enable = enable;

    ret = ioctl(inst->fd, DIS_SET_WIN_AUTOONOFF, &auto_onoff_param);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_keystone_get(hudi_handle handle, dis_type_e distype, dis_keystone_param_t *keystone_info)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!keystone_info)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    keystone_info->distype = distype;
    ret = ioctl(inst->fd, DIS_GET_KEYSTONE_PARAM, keystone_info);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_keystone_set(hudi_handle handle, dis_type_e distype, dis_keystone_param_t *keystone_args)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    keystone_args->distype = distype;
    ret = ioctl(inst->fd, DIS_SET_KEYSTONE_PARAM, keystone_args);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_keystone_4p_set(hudi_handle handle, dis_4p_keystone_info_t *keystone_4p_param)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!keystone_4p_param)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid keystone 4p parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_DST_KEYSTONE_RECT, keystone_4p_param);

    _hudi_display_mutex_unlock();

    if (ret != 0) {
        printf("[HUDI] keystone_4p_set ioctl failed: %d\n", ret);
    }

    return ret;
}

//keystone 4p 
//  (x0,y0) ---------------- (x3,y3)
//     |                         |
//     |                         |
//     |                         |
//     |                         |
//     |                         |
//  (x1,y1) ---------------- (x2,y2)
int hudi_display_keystone_angle_set(hudi_handle handle, dis_4p_keystone_info_t *keystone_angle_param)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!keystone_angle_param)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid keystone angle parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_DST_KEYSTONE_RECT, keystone_angle_param);

    _hudi_display_mutex_unlock();

    if (ret != 0) {
        printf("[HUDI] keystone_angle_set ioctl failed: %d\n", ret);
    }

    return ret;
}

int hudi_display_keystone_4p_get(hudi_handle handle, dis_4p_keystone_info_t *keystone_4p_info)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!keystone_4p_info)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid keystone 4p info pointer\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_GET_DST_KEYSTONE_RECT, keystone_4p_info);

    _hudi_display_mutex_unlock();

    if (ret != 0) {
        printf("[HUDI] keystone_4p_get ioctl failed: %d\n", ret);
    }

    return ret;
}

int hudi_display_tvsys_get(hudi_handle handle, dis_tvsys_t *tvsys_info)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!tvsys_info)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_GET_TVSYS, tvsys_info);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_tvsys_set(hudi_handle handle, dis_tvsys_t *tvsys_args)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_TVSYS, tvsys_args);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_dac_register(hudi_handle handle, dis_dac_param_t *dac_args)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_REGISTER_DAC, dac_args);

    _hudi_display_mutex_unlock();

    return ret;
}

int hudi_display_dac_unregister(hudi_handle handle, dis_dac_param_t *dac_args)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_UNREGISTER_DAC, dac_args);

    _hudi_display_mutex_unlock();

    return ret;
}

//for H17xx serials
static int hudi_display_pq_blob_abort(int fd, dis_type_e distype)
{
    dis_pq_blob_xfer_t xfer = { 0 };

    xfer.distype = distype;
    xfer.cmd = DIS_PQ_BLOB_CMD_ABORT;

    return ioctl(fd, DIS_SET_PQ_BLOB, &xfer);
}

//for H17xx serials
int hudi_display_pq_blob_set(hudi_handle handle, hudi_pq_blob_cfg *blob_cfg)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    dis_pq_blob_xfer_t xfer = { 0 };
    uint32_t offset = 0;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!blob_cfg || !blob_cfg->data || blob_cfg->size == 0 ||
        blob_cfg->size > UINT32_MAX)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display pq blob parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    xfer.distype = blob_cfg->distype;
    xfer.cmd = DIS_PQ_BLOB_CMD_BEGIN;
    xfer.total_size = (uint32_t)blob_cfg->size;
    ret = ioctl(inst->fd, DIS_SET_PQ_BLOB, &xfer);
    if (ret != 0)
    {
        _hudi_display_mutex_unlock();
        return ret;
    }

    while (offset < blob_cfg->size)
    {
        uint32_t chunk = (uint32_t)blob_cfg->size - offset;

        if (chunk > DIS_PQ_BLOB_DATA_MAX)
        {
            chunk = DIS_PQ_BLOB_DATA_MAX;
        }

        memset(&xfer, 0, sizeof(xfer));
        xfer.distype = blob_cfg->distype;
        xfer.cmd = DIS_PQ_BLOB_CMD_WRITE;
        xfer.offset = offset;
        xfer.size = chunk;
        memcpy(xfer.data, blob_cfg->data + offset, chunk);

        ret = ioctl(inst->fd, DIS_SET_PQ_BLOB, &xfer);
        if (ret != 0)
        {
            hudi_display_pq_blob_abort(inst->fd, blob_cfg->distype);
            _hudi_display_mutex_unlock();
            return ret;
        }

        offset += chunk;
    }

    memset(&xfer, 0, sizeof(xfer));
    xfer.distype = blob_cfg->distype;
    xfer.cmd = DIS_PQ_BLOB_CMD_FINISH;
    ret = ioctl(inst->fd, DIS_SET_PQ_BLOB, &xfer);
    if (ret != 0)
    {
        hudi_display_pq_blob_abort(inst->fd, blob_cfg->distype);
    }

    dis_pq_sharpness_count_t sharpness_count;
    sharpness_count.distype = blob_cfg->distype;
    ret = ioctl(inst->fd, DIS_GET_SHARPNESS_COUNT, &sharpness_count);
    printf("%s(), %s: sharpness count:%d\n", __func__, ret ? "fail" : "OK",
        (int)sharpness_count.count);

    dis_pq_color_temp_count_t color_temp_count;
    color_temp_count.distype = blob_cfg->distype;
    ret = ioctl(inst->fd, DIS_GET_DISP_COLOR_TEMP_COUNT, &color_temp_count);
    printf("%s(), %s: color temp count:%d\n", __func__, ret ? "fail" : "OK",
        (int)color_temp_count.count);

    _hudi_display_mutex_unlock();

    return ret;
}

//for H17xx serials
int hudi_display_sharpness_index_set(hudi_handle handle, dis_pq_sharpness_index_t *sharpness_index)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!sharpness_index)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display sharpness index parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_SHARPNESS_INDEX, sharpness_index);
    printf("%s(), sharpness_index=%d %s\n", __func__, (int)sharpness_index->index, ret ? "fail" : "OK");

    _hudi_display_mutex_unlock();

    return ret;
}

//for H17xx serials
int hudi_display_color_temp_index_set(hudi_handle handle, dis_pq_color_temp_index_t *color_temp_index)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!color_temp_index)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display color temp index parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_DISP_COLOR_TEMP_INDEX, color_temp_index);

    _hudi_display_mutex_unlock();

    return ret;
}

//for H17xx serials
int hudi_display_sharpness_count_get(hudi_handle handle, dis_pq_sharpness_count_t *sharpness_count)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!sharpness_count)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display sharpness count parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_GET_SHARPNESS_COUNT, sharpness_count);
    printf("%s(), %s: sharpness count:%d\n", __func__, ret ? "fail" : "OK",
        (int)sharpness_count->count);

    _hudi_display_mutex_unlock();

    return ret;
}

//for H17xx serials
int hudi_display_color_temp_count_get(hudi_handle handle, dis_pq_color_temp_count_t *color_temp_count)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    if (!color_temp_count)
    {
        hudi_log(HUDI_LL_ERROR, "Invalid display color temp count parameters\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_GET_DISP_COLOR_TEMP_COUNT, color_temp_count);
    printf("%s(), %s: color temp count:%d\n", __func__, ret ? "fail" : "OK",
        (int)color_temp_count->count);

    _hudi_display_mutex_unlock();

    return ret;
}

//for H17xx serials
int hudi_display_grm_cfg_set(hudi_handle handle, struct dis_dev_grm3_config *grm_cfg)
{
    hudi_display_instance_t *inst = (hudi_display_instance_t *)handle;
    int ret = 0;

    if (!inst || !inst->inited)
    {
        hudi_log(HUDI_LL_ERROR, "Display not open\n");
        return -1;
    }

    _hudi_display_mutex_lock();

    ret = ioctl(inst->fd, DIS_SET_GRM3_CONFIG, grm_cfg);

    _hudi_display_mutex_unlock();

    return ret;
}
