/**
 * @file cast_api.c
 * @author your name (you@domain.com)
 * @brief hichip cast api
 * @version 0.1
 * @date 2022-01-21
 *
 * @copyright Copyright (c) 2022
 *
 */

#include <sys/ioctl.h>

#include <time.h>
#include <pthread.h>
#include <hccast/hccast_scene.h>
#include <hcuapi/dis.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <hcuapi/snd.h>
#ifdef SUPPORT_UM_SLAVE
#include <kernel/drivers/hcusb.h>
#endif
#ifdef __HCRTOS__
#include <kernel/lib/fdt_api.h>
#endif

#include "com_api.h"
#include "osd_com.h"
#include "cast_api.h"
#include "data_mgr.h"
#include "cast_hid.h"
#include <hidalgo/hccast_hid.h>

#define DEFAULT_FRM_SIZE    (0x100000)

static bool m_is_demo = false;
static bool m_hid_is_demo = false;
static bool m_hidm_is_demo = false;

#ifdef SUPPORT_HID
int hccast_hid_callback_event(hccast_hid_report_evt_e event, char *data, unsigned int len)
{
    int ret = 0;
    control_msg_t ctl_msg = {0};

    (void)data;
    (void)len;

    switch (event) {
        case HCCAST_HID_EVT_TP_INVALID:
            ctl_msg.msg_type = MSG_TYPE_UM_INVALID_CERT;
            m_hid_is_demo = true;
            printf("[%s],line:%d. HCCAST_HID_EVT_TP_INVALID\n", __func__, __LINE__);
            break;
        case HCCAST_HID_EVT_TPM_INVALID:
            ctl_msg.msg_type = MSG_TYPE_UM_INVALID_CERT;
            m_hidm_is_demo = true;
            printf("[%s],line:%d. HCCAST_HID_EVT_TPM_INVALID\n", __func__, __LINE__);
            break;
        default:
            break;
    }

    if (0 != ctl_msg.msg_type)
        api_control_send_msg(&ctl_msg);

    return ret;
}
#endif

#ifdef USBMIRROR_SUPPORT
static char m_ium_uuid[40] = {0};
static char *g_um_upgrade_buf = NULL;
static unsigned int g_um_upgrade_size = 0;
static char *g_um_frame_buf = NULL;
static unsigned int g_um_frame_size = 0;
static hccast_ium_upg_bo_t ium_upg_buf_info;
static hccast_aum_upg_bo_t aum_upg_buf_info;
static int um_start_upgrade = 0;//0--idel, 1--download, 2--burning.
static unsigned char g_slave_port = 0xFF;
static int g_ium_vd_dis_mode = DIS_PILLBOX;
static int g_ium_full_screen = 0;
static int g_aum_full_screen = -1;
static hccast_um_param_t g_um_param;
static pthread_mutex_t m_ium_rotate_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_ium_black_detect = 0;
static int g_ium_photo_vscreen = 0;
static int g_ium_video_width = 0;
static int g_ium_video_height = 0;
static int g_ium_detect_zoomed = 0;
static int g_ium_feed_data_tick = -1;
static pthread_t g_ium_rotate_tid = 0;
static int g_ium_rotate_run = 0;
static int g_ium_dis_rotate = -1;
static int g_ium_rotate_mode = 0;
static int m_ium_photo_detect_en = 0;

static void ium_event_process_cb(int event, void *param1, void *param2);

void cast_um_free_upg_buf(void)
{
    if (g_um_upgrade_buf)
    {
        free(g_um_upgrade_buf);
        g_um_upgrade_buf = NULL;
        g_um_upgrade_size = 0;
    }
}

char *cast_um_alloc_upg_buf(int buf_len)
{
    char *upg_buf = NULL;

    if (um_start_upgrade == 0)
    {
        cast_um_free_upg_buf();
        g_um_upgrade_buf = malloc(buf_len);
        g_um_upgrade_size = buf_len;
        upg_buf = g_um_upgrade_buf;
        printf("um upg fw size: %d\n", buf_len);
    }

    return upg_buf;
}

static void *ium_burning_process(void *arg)
{
    sys_upg_flash_burn(ium_upg_buf_info.buf, ium_upg_buf_info.len);

    um_start_upgrade = 0;
    cast_um_free_upg_buf();

    return NULL;
}

static void *aum_burning_process(void *arg)
{
    sys_upg_flash_burn(aum_upg_buf_info.buf, aum_upg_buf_info.len);

    um_start_upgrade = 0;
    cast_um_free_upg_buf();

    return NULL;
}

void cast_api_set_volume(int vol)
{
    int snd_fd = open("/dev/sndC0i2so", O_WRONLY);
    if (snd_fd < 0)
    {
        printf("Open /dev/sndC0i2so fail.\n");
        return;
    }
    ioctl(snd_fd, SND_IOCTL_SET_VOLUME, &vol);
    close(snd_fd);
}

int cast_api_get_volume(void)
{
    int snd_fd = open("/dev/sndC0i2so", O_WRONLY);
    uint8_t vol = 0;
    if (snd_fd < 0)
    {
        return 0;
    }
    ioctl(snd_fd, SND_IOCTL_GET_VOLUME, &vol);
    //printf("get vol: %d\n", vol);
    close(snd_fd);

    return vol;
}

void cast_api_set_dis_zoom(av_area_t *src_rect,
                           av_area_t *dst_rect,
                           dis_scale_avtive_mode_e active_mode)
{
    int dis_fd = open("/dev/dis", O_WRONLY);

    if (dis_fd >= 0)
    {
        struct dis_zoom dz;
        dz.distype = DIS_TYPE_HD;
        dz.layer = DIS_LAYER_MAIN;
        dz.active_mode = active_mode;
        memcpy(&dz.src_area, src_rect, sizeof(struct av_area));
        memcpy(&dz.dst_area, dst_rect, sizeof(struct av_area));
        ioctl(dis_fd, DIS_SET_ZOOM, &dz);
        close(dis_fd);
    }
}

void cast_api_set_aspect_mode(dis_tv_mode_e ratio,
                              dis_mode_e dis_mode,
                              dis_scale_avtive_mode_e active_mode)
{
    int fd = open("/dev/dis", O_RDWR);
    if ( fd < 0)
        return;
    dis_aspect_mode_t aspect = {0};
    aspect.distype = DIS_TYPE_HD;
    aspect.tv_mode = ratio;
    aspect.dis_mode = dis_mode;
    aspect.active_mode = active_mode;
    ioctl(fd, DIS_SET_ASPECT_MODE, &aspect);
    close(fd);
}

void cast_um_set_dis_zoom(hccast_um_zoom_info_t *um_zoom_info, int active_mode)
{
    av_area_t src_rect;
    av_area_t dst_rect;

    memcpy(&src_rect, &um_zoom_info->src_rect, sizeof(av_area_t));
    memcpy(&dst_rect, &um_zoom_info->dst_rect, sizeof(av_area_t));

    cast_api_set_dis_zoom(&src_rect, &dst_rect, active_mode);
}

static int cast_api_um_rotate_angle_convert(int rotate_mode)
{
    rotate_type_e rotate_angle = 0;

    switch (rotate_mode)
    {
        case HCCAST_UM_SCREEN_ROTATE_0:
            rotate_angle = ROTATE_TYPE_0;
            break;
        case HCCAST_UM_SCREEN_ROTATE_90:
            rotate_angle = ROTATE_TYPE_90;
            break;
        case HCCAST_UM_SCREEN_ROTATE_180:
            rotate_angle = ROTATE_TYPE_180;
            break;
        case HCCAST_UM_SCREEN_ROTATE_270:
            rotate_angle = ROTATE_TYPE_270;
            break;
        default:
            rotate_angle = ROTATE_TYPE_0;
            break;
    }

    return rotate_angle;
}

static void cast_vscreen_detect_enable(int enable)
{
    struct dis_miracast_vscreen_detect_param mpara = { 0 };
    int fd = -1;

    fd = open("/dev/dis", O_RDWR);
    if (fd < 0)
    {
        return ;
    }

    mpara.distype = DIS_TYPE_HD;
    if (enable)
    {
        mpara.on = 1;
    }
    else
    {
        mpara.on = 0;
    }

    if (m_ium_photo_detect_en)
        mpara.cast_photo_detect = true;

    ioctl(fd, DIS_SET_MIRACAST_VSRCEEN_DETECT, &mpara);

    close(fd);
}

static void cast_get_picture_area(av_area_t *src_rect)
{
    int fd = open("/dev/dis" , O_RDWR);
    if(fd < 0)
        return;

    dis_screen_info_t picture_info = { 0 };

    picture_info.distype = DIS_TYPE_HD;
    ioctl(fd , DIS_GET_MIRACAST_PICTURE_ARER , &picture_info);
    src_rect->x = picture_info.area.x;
    src_rect->y = picture_info.area.y;
    src_rect->w = picture_info.area.w;
    src_rect->h = picture_info.area.h;

    printf("%s %d %d %d %d\n",__FUNCTION__,
           src_rect->x ,
           src_rect->y,
           src_rect->w,
           src_rect->h);

    close(fd);
}

static int cast_get_current_pic_info(struct dis_display_info *mpinfo)
{
    int fd = -1;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0)
    {
        return -1;
    }

    mpinfo->distype = DIS_TYPE_HD;
    mpinfo->info.layer = DIS_PIC_LAYER_MAIN;
    ioctl(fd, DIS_GET_DISPLAY_INFO, (uint32_t)mpinfo);
    close(fd);
    return 0;
}

static int cast_get_video_info(int *width, int *heigth)
{
    struct dis_display_info mpinfo = {0};

    cast_get_current_pic_info(&mpinfo);
    
    if ((!mpinfo.info.pic_height) || (!mpinfo.info.pic_width))
    {
        printf("mpinfo param error.\n");
        return -1;
    }


    if ((mpinfo.info.rotate_mode == ROTATE_TYPE_90 ||mpinfo.info.rotate_mode == ROTATE_TYPE_270))
    {
        *width = mpinfo.info.pic_height;//mpinfo.info.pic_dis_area.h;
        *heigth = mpinfo.info.pic_width;//mpinfo.info.pic_dis_area.w;
    }
    else
    {
        *width = mpinfo.info.pic_width;//mpinfo.info.pic_dis_area.w;
        *heigth = mpinfo.info.pic_height;//mpinfo.info.pic_dis_area.h;
    }

    printf("video info: rotate=%d, w:%d, h:%d\n",
           mpinfo.info.rotate_mode, *width, *heigth);

    return 0;
}

static void cast_dis_rotate_set(int rotate, int enable)
{
    int fd = -1;
    dis_rotate_t dis_rotate;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0)
    {
        printf("%s open dis error.\n", __func__);
        return ;
    }

    dis_rotate.distype = DIS_TYPE_HD;
    dis_rotate.enable = enable;
    dis_rotate.mirror_enable = 0;
    dis_rotate.angle = rotate;
    dis_rotate.layer = DIS_LAYER_MAIN;

    ioctl(fd, DIS_SET_ROTATE, &dis_rotate);
    printf("set dis rotate done\n");
    close(fd);
}

static int cast_get_dis_rotate(int *dis_rotate)
{
    int fd = -1;
    int ret = 0;
    struct dis_display_info dis_info;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0)
    {
        return -1;
    }

    dis_info.distype = DIS_TYPE_HD;
    dis_info.info.layer = DIS_PIC_LAYER_MAIN;
    ret = ioctl(fd, DIS_GET_DISPLAY_INFO, &dis_info);

    *dis_rotate = dis_info.info.rotate_mode;

    close(fd);
    return ret;
}

static int cast_ium_rotation_setting_handle(void)
{
    int temp = 0;
    hccast_um_zoom_info_t zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }};
    hccast_um_param_t um_param;
    hccast_um_param_get(&um_param);

    if ((um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_90) || (um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_270))
    {
        temp = 1;
    }
    else
    {
        temp = 0;
    }

    g_ium_feed_data_tick = api_get_time_ms();
    g_ium_dis_rotate = -1;

    //for avoid every time will call back the vscreen_detect_enable.
    if (temp != g_ium_black_detect)
    {
        if (temp)
        {
            cast_vscreen_detect_enable(1);
            g_ium_black_detect = 1;
        }
        else
        {
            cast_vscreen_detect_enable(0);
            cast_um_set_dis_zoom(&zoom_info, DIS_SCALE_ACTIVE_NEXTFRAME);
            cast_dis_rotate_set(ROTATE_TYPE_0, 0);
            g_ium_detect_zoomed = 0;
            g_ium_photo_vscreen = 0;
            g_ium_black_detect = 0;
        }
    }

    return 0;
}

static void *cast_ium_dis_rotate_task(void *arg)
{
    while(g_ium_rotate_run)
    {
        pthread_mutex_lock(&m_ium_rotate_mutex);
        if (g_ium_dis_rotate!= -1 && (api_get_time_ms() - g_ium_feed_data_tick >= 200))
        {
            cast_dis_rotate_set(g_ium_dis_rotate, 1);
            g_ium_dis_rotate = -1;
        }
        pthread_mutex_unlock(&m_ium_rotate_mutex);
        usleep(20*1000);
    }

    printf("%s exit!\n", __func__);

    return NULL;
}

static int cast_ium_screen_detect_handle(int is_v_screen)
{
    int src_w;
    int src_h;
    float ratio_pic = 0.0;
    float ratio_scr = 0.0;
    dis_screen_info_t dis_area = {0};
    int flip_rotate = 0;
    int flip_mirror = 0;
    int cur_tick = 0;
    av_area_t m_picture_info = { 0, 0, 1920, 1080};
    int m_pic_vdec_w = 1920;
    int m_pic_vdec_h = 1080;
    int dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
    hccast_um_zoom_info_t zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }};
    hccast_um_param_t um_param;
    hccast_um_param_get(&um_param);
    api_get_flip_info(&flip_rotate, &flip_mirror);
    api_get_screen_info(&dis_area);

    if (dis_area.area.w >= dis_area.area.h)
    {
        ratio_scr = (float)dis_area.area.w / dis_area.area.h;
        src_h = dis_area.area.w;
        src_w = dis_area.area.h;
    }
    else
    {
        ratio_scr = (float)dis_area.area.h / dis_area.area.w;
        src_w = dis_area.area.w;
        src_h = dis_area.area.h;
    }

    if (cast_get_video_info(&m_pic_vdec_w, &m_pic_vdec_h) < 0)
    {
        return -1;
    }

    pthread_mutex_lock(&m_ium_rotate_mutex);

    if (m_pic_vdec_w >= m_pic_vdec_h)
    {
        cast_get_picture_area(&m_picture_info);

        if (m_picture_info.h > (m_picture_info.w+8))
        {
            printf("V_SCR\n");
            ratio_pic = (float)m_picture_info.h / m_picture_info.w;

            if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
            {
                zoom_info.src_rect.x = 0;
                zoom_info.src_rect.y = (m_picture_info.x * 1080) / m_pic_vdec_w;
                zoom_info.src_rect.w = 1920;
                zoom_info.src_rect.h = 1080 - 2 * zoom_info.src_rect.y;

                if (um_param.full_screen_en == 0)
                {
                    if (ratio_scr > ratio_pic)
                    {
                        int x = src_w * m_picture_info.h / m_picture_info.w;
                        int pillbox_dst_w = x * 1920 / src_h;
                        int pillbox_dst_h = 1080;
                        zoom_info.dst_rect.w = pillbox_dst_w;
                        zoom_info.dst_rect.x = (1920 - zoom_info.dst_rect.w)/2;

                    }
                    else
                    {
                        int x = src_h * m_picture_info.w / m_picture_info.h;
                        int pillbox_dst_h = x * 1080 / src_w;
                        int pillbox_dst_w = 1920;
                        zoom_info.dst_rect.h = pillbox_dst_h;
                        zoom_info.dst_rect.y = (1080 - zoom_info.dst_rect.h)/2;
                    }
                }
            }
            else
            {
                zoom_info.src_rect.x = (m_picture_info.x * 1920) / m_pic_vdec_w;
                zoom_info.src_rect.y = 0;
                zoom_info.src_rect.w = 1920 - 2 * zoom_info.src_rect.x;
                zoom_info.src_rect.h = 1080;

                if (um_param.full_screen_en == 0)
                {
                    if (ratio_scr > ratio_pic)
                    {
                        int x = src_w * m_picture_info.h / m_picture_info.w;
                        int pillbox_dst_w = x * 1920 / src_h;
                        int pillbox_dst_h = 1080;
                        zoom_info.dst_rect.h = pillbox_dst_w * 1080 / 1920;
                        zoom_info.dst_rect.y = (1080 - zoom_info.dst_rect.h)/2;

                    }
                    else
                    {
                        int x = src_h * m_picture_info.w / m_picture_info.h;
                        int pillbox_dst_h = x * 1080 / src_w;
                        int pillbox_dst_w = 1920;
                        zoom_info.dst_rect.w = pillbox_dst_h * 1920 / 1080;
                        zoom_info.dst_rect.x = (1920 - zoom_info.dst_rect.w)/2;
                    }
                }
            }

            g_ium_dis_rotate = (flip_rotate + cast_api_um_rotate_angle_convert(um_param.screen_rotate_en)) % 4;
            g_ium_vd_dis_mode = DIS_NORMAL_SCALE;
            int dis_rotate;
            if (cast_get_dis_rotate(&dis_rotate) < 0)
            {
                printf("Get dis rotate error.\n");
                cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
            }
            else
            {
                if (dis_rotate == g_ium_dis_rotate)
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                    dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                    g_ium_dis_rotate = -1;
                }
                else
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_NEXTFRAME);
                    dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
                }
            }

            cast_um_set_dis_zoom(&zoom_info, dis_active_mode);
            g_ium_photo_vscreen = 1;
            g_ium_detect_zoomed = 1;
            g_ium_feed_data_tick = api_get_time_ms();
        }
        else
        {
            printf("H_SCR\n");
            if (um_param.screen_rotate_auto)
                g_ium_dis_rotate = (flip_rotate + ROTATE_TYPE_0) % 4;

            g_ium_vd_dis_mode = DIS_PILLBOX;
            int dis_rotate;
            if (cast_get_dis_rotate(&dis_rotate) < 0)
            {
                printf("Get dis rotate error.\n");
                cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
            }
            else
            {
                if (dis_rotate == g_ium_dis_rotate || g_ium_dis_rotate == -1)
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
                    dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
                    if (dis_rotate == g_ium_dis_rotate)
                        g_ium_dis_rotate = -1;
                }
                else
                {
                    cast_api_set_aspect_mode(DIS_TV_16_9, g_ium_vd_dis_mode, DIS_SCALE_ACTIVE_NEXTFRAME);
                }
            }

            cast_um_set_dis_zoom(&zoom_info, dis_active_mode);
            g_ium_detect_zoomed = 0;
            g_ium_photo_vscreen = 0;
            g_ium_feed_data_tick = api_get_time_ms();
        }
    }
    else
    {
        int expect_dis_rotate = (flip_rotate + cast_api_um_rotate_angle_convert(um_param.screen_rotate_en)) % 4;
        int dis_rotate;
        if (cast_get_dis_rotate(&dis_rotate) < 0)
        {
            printf("Get dis rotate error.\n");
            dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
        }
        else
        {
            if (dis_rotate == expect_dis_rotate)
            {
                dis_active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
            }
            else
            {
                dis_active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
            }
        }

        cast_um_set_dis_zoom(&zoom_info, dis_active_mode);
        g_ium_detect_zoomed = 0;
        g_ium_photo_vscreen = 0;
    }

    pthread_mutex_unlock(&m_ium_rotate_mutex);

    return 0;
}

static void cast_ium_vscreen_detect_start(void)
{
    hccast_um_param_t um_param;
    hccast_um_param_get(&um_param);

    if ((um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_90) || (um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_270))
    {
        cast_vscreen_detect_enable(1);
        g_ium_black_detect = 1;
    }
    else
    {
        cast_vscreen_detect_enable(0);
        g_ium_black_detect = 0;
    }

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    g_ium_rotate_run = 1;
    if (pthread_create(&g_ium_rotate_tid, &attr, cast_ium_dis_rotate_task, NULL) < 0)
    {
        printf("Create cast_ium_dis_rotate_task error.\n");
    }
}

static void cast_ium_vscreen_detect_stop(void)
{
    hccast_um_zoom_info_t zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }};
    g_ium_rotate_run = 0;
    if (g_ium_rotate_tid > 0)
    {
        pthread_join(g_ium_rotate_tid, NULL);
        g_ium_rotate_tid = 0;
        cast_um_set_dis_zoom(&zoom_info, DIS_SCALE_ACTIVE_IMMEDIATELY);
        cast_vscreen_detect_enable(0);
        cast_dis_rotate_set(ROTATE_TYPE_0, 0);
        g_ium_photo_vscreen = 0;
        g_ium_detect_zoomed = 0;
        g_ium_feed_data_tick = -1;
        g_ium_black_detect = 0;
        g_ium_dis_rotate = -1;
    }
}

int cast_api_ium_get_rotate_info(hccast_ium_screen_mode_t *ium_screen_mode, hccast_um_rotate_info_t *rotate_info)
{
    rotate_type_e final_rotate_angle = 0;
    rotate_type_e ium_rotate_mode_angle = 0;
    rotate_type_e rotate_seting_angle = 0;
    rotate_type_e display_rotate = 0;
    int expect_vd_dis_mode = 0;
    hccast_um_param_t um_param;
    int video_width;
    int video_height;
    int ium_rotate_mode;
    int flip_rotate = 0;
    int flip_mirror = 0;
    int vscreen = 0;
    int maybe_photo_ui = 0;

    if (!ium_screen_mode || !rotate_info)
    {
        return -1;
    }

    pthread_mutex_lock(&m_ium_rotate_mutex);

    if (m_ium_photo_detect_en)
    {
        cast_ium_rotation_setting_handle();
        g_ium_video_width = ium_screen_mode->video_width;
        g_ium_video_height = ium_screen_mode->video_height;
    }

    hccast_um_param_get(&um_param);
    video_width = ium_screen_mode->video_width;
    video_height = ium_screen_mode->video_height;
    ium_rotate_mode = ium_screen_mode->rotate_mode;
    api_get_flip_info(&flip_rotate, &flip_mirror);

    if (!um_param.screen_rotate_en)
    {
        ium_rotate_mode_angle = cast_api_um_rotate_angle_convert(ium_rotate_mode);
        rotate_seting_angle = cast_api_um_rotate_angle_convert(um_param.screen_rotate_en);
        display_rotate = flip_rotate % 4;//flip_rotate;
        final_rotate_angle = (ium_rotate_mode_angle + flip_rotate) % 4;//Angle superposition calculation.

        if (video_width >= video_height)
        {
            //See as VSCR
            if ((ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_270) || (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_90))
            {
                expect_vd_dis_mode = DIS_PILLBOX;
                vscreen = 1;
            }
            else
            {
                if (um_param.full_screen_en)
                {
                    expect_vd_dis_mode = DIS_NORMAL_SCALE;
                }
                else
                {
                    expect_vd_dis_mode = DIS_PILLBOX;
                }
            }
        }
        else
        {
            //see as HSCR
            if ((ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_270) || (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_90))
            {
                if (um_param.full_screen_en)
                {
                    expect_vd_dis_mode = DIS_NORMAL_SCALE;
                }
                else
                {
                    expect_vd_dis_mode = DIS_PILLBOX;
                }  
            }
            else
            {
                expect_vd_dis_mode = DIS_PILLBOX;
                vscreen = 1;
            }
        }
    }
    else
    {
        ium_rotate_mode_angle = cast_api_um_rotate_angle_convert(ium_rotate_mode);
        rotate_seting_angle = cast_api_um_rotate_angle_convert(um_param.screen_rotate_en);
        display_rotate = (flip_rotate + rotate_seting_angle) % 4;
        final_rotate_angle = (ium_rotate_mode_angle + flip_rotate + rotate_seting_angle) % 4;//Angle superposition calculation.

        if (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_0)
        {
            if ((video_height > video_width))
            {
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
                else
                {
                    expect_vd_dis_mode = DIS_PILLBOX;
                }

                vscreen = 1;
            }
            else
            {
                //HSCR.
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.screen_rotate_auto && !g_ium_detect_zoomed)
                    {
                        final_rotate_angle = (ROTATE_TYPE_0 + flip_rotate) % 4;
                        display_rotate = flip_rotate % 4;
                        if (um_param.full_screen_en)
                        {
                            expect_vd_dis_mode = DIS_NORMAL_SCALE;
                        }
                        else
                        {
                            expect_vd_dis_mode = DIS_PILLBOX;
                        }
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }   
                else
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }

                maybe_photo_ui = 1;
            }
        }
        else if ((ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_270) || (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_90))
        {
            if (video_width >= video_height)
            {
                //See as VSCR
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
                else
                {
                    expect_vd_dis_mode = DIS_PILLBOX;
                }

                vscreen = 1;
            }
            else
            {
                //The case actually is a vertical screen stream but see as HSCR.
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.screen_rotate_auto)
                    {
                        final_rotate_angle = (ium_rotate_mode_angle + flip_rotate) % 4;
                        display_rotate = flip_rotate % 4;
                        if (um_param.full_screen_en)
                        {
                            expect_vd_dis_mode = DIS_NORMAL_SCALE;
                        }
                        else
                        {
                            expect_vd_dis_mode = DIS_PILLBOX;
                        }
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
                else
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
            }
        }
        else if (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_180)
        {
            if (video_width >= video_height)
            {
                //The case actually is a horizontal screen stream see as HSCR.
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.screen_rotate_auto)
                    {
                        final_rotate_angle = (ium_rotate_mode_angle + flip_rotate) % 4;
                        display_rotate = flip_rotate % 4;
                        if (um_param.full_screen_en)
                        {
                            expect_vd_dis_mode = DIS_NORMAL_SCALE;
                        }
                        else
                        {
                            expect_vd_dis_mode = DIS_PILLBOX;
                        }
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
                else
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
            }
            else
            {
                //The case actually is a vertical screen stream but see as VSCR.
                if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
                {
                    if (um_param.full_screen_en)
                    {
                        expect_vd_dis_mode = DIS_NORMAL_SCALE;
                    }
                    else
                    {
                        expect_vd_dis_mode = DIS_PILLBOX;
                    }
                }
                else
                {
                    expect_vd_dis_mode = DIS_PILLBOX;
                }

                vscreen = 1;
            }
        }
    }

    if (maybe_photo_ui)
    {
        if (g_ium_detect_zoomed)
        {
            expect_vd_dis_mode = g_ium_vd_dis_mode;
        }
    }
    else
    {
        if (g_ium_detect_zoomed)
        {
            hccast_um_zoom_info_t zoom_info = {{ 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 }};
            cast_um_set_dis_zoom(&zoom_info, DIS_SCALE_ACTIVE_IMMEDIATELY);
            g_ium_detect_zoomed = 0;
        }
    }

    if (expect_vd_dis_mode !=  g_ium_vd_dis_mode)
    {
        if (um_param.full_screen_en != g_ium_full_screen)
            cast_api_set_aspect_mode(DIS_TV_16_9, expect_vd_dis_mode, DIS_SCALE_ACTIVE_IMMEDIATELY);
         else
            cast_api_set_aspect_mode(DIS_TV_16_9, expect_vd_dis_mode, DIS_SCALE_ACTIVE_NEXTFRAME);
        g_ium_vd_dis_mode = expect_vd_dis_mode;
        g_ium_full_screen = um_param.full_screen_en;
    }

    rotate_info->rotate_angle = final_rotate_angle;
    rotate_info->flip_mode = flip_mirror;

#ifdef SUPPORT_HID
    hccast_hid_video_info_t hid_video_info = {0};
    if ((ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_270) || (ium_rotate_mode == HCCAST_UM_SCREEN_ROTATE_90))
    {
        hid_video_info.w = video_height;
        hid_video_info.h = video_width;
    }
    else
    {
        hid_video_info.w = video_width;
        hid_video_info.h = video_height;
    }
    hid_video_info.cast_type = HCCAST_HID_SERV_IUM;
    hid_video_info.full_screen = (expect_vd_dis_mode == DIS_NORMAL_SCALE) ? 1 : 0;
    hid_video_info.rotate = display_rotate;
    hid_video_info.flip = flip_mirror;
    hccast_hid_video_info_set(&hid_video_info);
#endif

    pthread_mutex_unlock(&m_ium_rotate_mutex);
    return 0;
}

int cast_api_aum_get_rotate_info(hccast_aum_screen_mode_t *aum_screen_mode, hccast_um_rotate_info_t *rotate_info)
{
    rotate_type_e final_rotate_angle = 0;
    rotate_type_e rotate_seting_angle = 0;
    hccast_um_param_t um_param;
    int flip_rotate = 0;
    int flip_mirror = 0;

    if (!aum_screen_mode || !rotate_info)
    {
        return -1;
    }

    memcpy(&um_param, &g_um_param, sizeof(hccast_um_param_t));
    api_get_flip_info(&flip_rotate, &flip_mirror);

    if (!um_param.screen_rotate_en)
    {
        final_rotate_angle = (ROTATE_TYPE_0 + flip_rotate) % 4;//Angle superposition calculation.
    }
    else
    {
        if ((um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_90 \
            || um_param.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_270) \
            && um_param.screen_rotate_auto && aum_screen_mode->mode)
        {
            final_rotate_angle = (ROTATE_TYPE_0 + flip_rotate) % 4;//ROTATE_TYPE_0
        }
        else
        {
            rotate_seting_angle = cast_api_um_rotate_angle_convert(um_param.screen_rotate_en);
            final_rotate_angle = (flip_rotate + rotate_seting_angle) % 4;//Angle superposition calculation.
        }
    }

    rotate_info->rotate_angle = final_rotate_angle;
    rotate_info->flip_mode = flip_mirror;

    return 0;
}

int cast_api_ium_set_dis_aspect_mode(void)
{
    hccast_um_param_t um_param;
    hccast_um_zoom_info_t um_zoom_info = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}};

    hccast_um_param_get(&um_param);

    if (um_param.full_screen_en)
    {
        cast_api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);
        cast_um_set_dis_zoom(&um_zoom_info, DIS_SCALE_ACTIVE_IMMEDIATELY);
        g_ium_vd_dis_mode = DIS_NORMAL_SCALE;
    }
    else
    {
        cast_api_set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
        cast_um_set_dis_zoom(&um_zoom_info, DIS_SCALE_ACTIVE_IMMEDIATELY);
        g_ium_vd_dis_mode = DIS_PILLBOX;
    }

    return 0;
}

int cast_api_aum_set_dis_aspect_mode(hccast_aum_screen_mode_t *screen_mode)
{
    hccast_um_param_t um_param;
    hccast_um_zoom_info_t um_zoom_info = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}};
    rotate_type_e rotate_seting_angle;
    rotate_type_e display_rotate = 0;
    int full_screen = 0;
    int flip_rotate = 0;
    int flip_mirror = 0;
    float ratio;
    dis_screen_info_t dis_area = {0};
    int src_w;
    int src_h;
    float ratio_pic = 0.0;
    float ratio_scr = 0.0;
    int active_mode = DIS_SCALE_ACTIVE_NEXTFRAME;
    int dis_mode;
    
    if (!screen_mode)
    {
        return -1;
    }

    api_get_screen_info(&dis_area);
    memcpy(&um_param, &g_um_param, sizeof(um_param));
    api_get_flip_info(&flip_rotate, &flip_mirror);
    rotate_seting_angle = cast_api_um_rotate_angle_convert(um_param.screen_rotate_en);

    if (dis_area.area.w >= dis_area.area.h)
    {
        ratio_scr = (float)dis_area.area.w / dis_area.area.h;
        src_h = dis_area.area.h;
        src_w = dis_area.area.w;
    }
    else
    {
        ratio_scr = (float)dis_area.area.h / dis_area.area.w;
        src_w = dis_area.area.h;
        src_h = dis_area.area.w;
    }

    if (screen_mode->mode)
    {
        ratio_pic = (float)screen_mode->screen_width / screen_mode->screen_height;
    }
    else
    {
        ratio_pic = (float)screen_mode->screen_height / screen_mode->screen_width;
    }

    //printf("screen w: %d, h: %d, radio: %f %f\n", dis_area.area.w, dis_area.area.h, ratio_scr, ratio_pic);

    if (!screen_mode->mode)//VSCR
    {
        ratio = (float)screen_mode->screen_height / (float)screen_mode->screen_width;
        if ((rotate_seting_angle == ROTATE_TYPE_270) || (rotate_seting_angle == ROTATE_TYPE_90))
        {
            if (ratio > 1.8)
            {
                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    um_zoom_info.src_rect.h = (screen_mode->screen_width * 1920) / screen_mode->screen_height;
                    um_zoom_info.src_rect.y = (1080 - um_zoom_info.src_rect.h) / 2;
                    
                }
                else
                {
                    int tmp_h = (screen_mode->screen_width * 1920) / screen_mode->screen_height;
                    um_zoom_info.src_rect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
                    um_zoom_info.src_rect.x = (1920 - um_zoom_info.src_rect.w) / 2;
                    um_zoom_info.src_rect.h = 1080;
                    um_zoom_info.src_rect.y = 0;
                }
            }
            else
            {
                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    um_zoom_info.src_rect.w = (screen_mode->screen_height * 1080) / screen_mode->screen_width;
                    um_zoom_info.src_rect.x = (1920 - um_zoom_info.src_rect.w) / 2;
                }
                else
                {
                    int tmp_w = (screen_mode->screen_height * 1080) / screen_mode->screen_width;
                    um_zoom_info.src_rect.h = tmp_w * 1080 / 1920;
                    um_zoom_info.src_rect.y = (1080 - um_zoom_info.src_rect.h) / 2;
                    um_zoom_info.src_rect.w = 1920;
                    um_zoom_info.src_rect.x = 0;
                }
            }

            if (um_param.full_screen_en)
            {
                full_screen = 1;
            }
            else
            {
                full_screen = 0;
                
                if (ratio_scr >= ratio_pic)
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        um_zoom_info.dst_rect.w = ratio_pic * 1920 / ratio_scr;
                        um_zoom_info.dst_rect.x = (1920 - um_zoom_info.dst_rect.w) / 2;
                    }
                    else
                    { 
                        um_zoom_info.dst_rect.h = ratio_pic * 1080 / ratio_scr;
                        um_zoom_info.dst_rect.y = (1080 - um_zoom_info.dst_rect.h) / 2;
                    }
                }
                else
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        um_zoom_info.dst_rect.h = ratio_scr * 1080 / ratio_pic;
                        um_zoom_info.dst_rect.y = (1080 - um_zoom_info.dst_rect.h)/2;
                    }
                    else
                    {
                        um_zoom_info.dst_rect.w = ratio_scr * 1920 / ratio_pic;
                        um_zoom_info.dst_rect.x = (1920 - um_zoom_info.dst_rect.w) / 2;
                    }
                }
            }

            dis_mode = DIS_NORMAL_SCALE;
        }
        else
        {
            //Fix for fold phone.
            if (ratio < 1.8)
            {
                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    //(screen_mode->screen_height * 1080) / screen_mode->screen_width / 1920 * 1080;
                    um_zoom_info.src_rect.h = screen_mode->screen_height * 1080 * 1080 / 1920 / screen_mode->screen_width;
                    um_zoom_info.src_rect.y = (1080 - um_zoom_info.src_rect.h) / 2;

                    um_zoom_info.dst_rect.w = screen_mode->screen_width * src_h / screen_mode->screen_height * 1920 / src_w;
                    um_zoom_info.dst_rect.x = (1920 - um_zoom_info.dst_rect.w) / 2;
                }
                else
                {
                    int tmp_h = screen_mode->screen_height * 1080 * 1080 / 1920 / screen_mode->screen_width;
                    um_zoom_info.src_rect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
                    um_zoom_info.src_rect.x = (1920 - um_zoom_info.src_rect.w) / 2;
                    um_zoom_info.src_rect.h = 1080;
                    um_zoom_info.src_rect.y = 0;

                    um_zoom_info.dst_rect.h = screen_mode->screen_width * src_h / screen_mode->screen_height * 1920 / src_w * 1080 / 1920;
                    um_zoom_info.dst_rect.y = (1080 - um_zoom_info.dst_rect.h) / 2;
                }

                dis_mode = DIS_NORMAL_SCALE;
            }
            else
            {
                dis_mode = DIS_PILLBOX;
            }

            full_screen = 0;
        }
    }
    else if (screen_mode->mode)
    {
        ratio = (float)screen_mode->screen_width / (float)screen_mode->screen_height;
        if ((rotate_seting_angle == ROTATE_TYPE_180) || (rotate_seting_angle == ROTATE_TYPE_0) || um_param.screen_rotate_auto)
        {
            if (ratio > 1.8)
            {       
                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    um_zoom_info.src_rect.h = (screen_mode->screen_height * 1920) / screen_mode->screen_width;
                    um_zoom_info.src_rect.y = (1080 - um_zoom_info.src_rect.h) / 2;
                }
                else
                {
                    int tmp_h = (screen_mode->screen_height * 1920) / screen_mode->screen_width;
                    um_zoom_info.src_rect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
                    um_zoom_info.src_rect.x = (1920 - um_zoom_info.src_rect.w) / 2;
                    um_zoom_info.src_rect.h = 1080;
                    um_zoom_info.src_rect.y = 0;
                }
            }
            else
            {
                if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                {
                    um_zoom_info.src_rect.w = (screen_mode->screen_width * 1080) / screen_mode->screen_height;
                    um_zoom_info.src_rect.x = (1920 - um_zoom_info.src_rect.w) / 2;
                }
                else
                {
                    int tmp_w = (screen_mode->screen_width * 1080) / screen_mode->screen_height;
                    um_zoom_info.src_rect.h = tmp_w * 1080 / 1920;
                    um_zoom_info.src_rect.y = (1080 - um_zoom_info.src_rect.h) / 2;
                    um_zoom_info.src_rect.w = 1920;
                    um_zoom_info.src_rect.x = 0;
                }
            }

            if (um_param.full_screen_en)
            {
                full_screen = 1;
            }
            else
            {
                full_screen = 0;

                if (ratio_scr >= ratio_pic)
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        um_zoom_info.dst_rect.w = ratio_pic * 1920 / ratio_scr;
                        um_zoom_info.dst_rect.x = (1920 - um_zoom_info.dst_rect.w) / 2;
                    }
                    else
                    { 
                        um_zoom_info.dst_rect.h = ratio_pic * 1080 / ratio_scr;
                        um_zoom_info.dst_rect.y = (1080 - um_zoom_info.dst_rect.h) / 2;
                    }
                }
                else
                {
                    if (flip_rotate == ROTATE_TYPE_0 || flip_rotate == ROTATE_TYPE_180)
                    {
                        um_zoom_info.dst_rect.h = ratio_scr * 1080 / ratio_pic;
                        um_zoom_info.dst_rect.y = (1080 - um_zoom_info.dst_rect.h)/2;
                    }
                    else
                    {
                        um_zoom_info.dst_rect.w = ratio_scr * 1920 / ratio_pic;
                        um_zoom_info.dst_rect.x = (1920 - um_zoom_info.dst_rect.w) / 2;
                    }
                }
            }

            dis_mode = DIS_NORMAL_SCALE;
        }
        else
        {
            dis_mode = DIS_PILLBOX;
            full_screen = 0;
        }
    }

    if (um_param.full_screen_en != g_aum_full_screen)
    {
        active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
    }

    g_aum_full_screen = um_param.full_screen_en;
    cast_api_set_aspect_mode(DIS_TV_16_9, dis_mode, active_mode);
    cast_um_set_dis_zoom(&um_zoom_info, active_mode);

    if (!um_param.screen_rotate_en)
    {
        display_rotate = (ROTATE_TYPE_0 + flip_rotate) % 4;
    }
    else
    {
        if (um_param.screen_rotate_auto && screen_mode->mode)
        {
            display_rotate = (ROTATE_TYPE_0 + flip_rotate) % 4;
        }
        else
        {
            display_rotate = (flip_rotate + rotate_seting_angle) % 4;
        }
    }

#ifdef SUPPORT_HID
    hccast_hid_video_info_t hid_video_info;
    hid_video_info.w = screen_mode->screen_width;
    hid_video_info.h = screen_mode->screen_height;
    hid_video_info.cast_type = HCCAST_HID_SERV_AUM;
    hid_video_info.full_screen = full_screen ? 1 : 0;
    hid_video_info.rotate = display_rotate;
    hid_video_info.flip = flip_mirror;
    hccast_hid_video_info_set(&hid_video_info);
#endif

    return 0;
}

static void ium_event_process_cb(int event, void *param1, void *param2)
{
    control_msg_t ctl_msg = {0};
    int got_data_len;
    int total_data_len ;
    app_data_t* app_data = data_mgr_app_get();

    if ((event != HCCAST_IUM_EVT_GET_FLIP_MODE) \
        && (event != HCCAST_IUM_EVT_UPG_DOWNLOAD_PROGRESS) \
        && (event != HCCAST_IUM_EVT_GET_ROTATION_INFO))
        printf("ium event: %d\n", event);

    switch (event)
    {
        case HCCAST_IUM_EVT_DEVICE_ADD:
            um_start_upgrade = 0;
            ctl_msg.msg_type = MSG_TYPE_IUM_DEV_ADD;
            break;
        case HCCAST_IUM_EVT_DEVICE_REMOVE:
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_DEVICE_REMOVE;
            break;
        case HCCAST_IUM_EVT_MIRROR_START:
            printf("%s(), line:%d. HCCAST_IUM_EVT_MIRROR_START\n", __func__, __LINE__);
            //hccast_scene_switch(HCCAST_SCENE_IUMIRROR);
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_START;
#ifdef SUPPORT_HID
            cast_hid_start(CAST_HID_CHANNEL_IUM);
#endif
            api_osd_off_time(1000);

            cast_api_set_volume(100);
            printf("%s set vol to 100\n", __func__);
            if (m_ium_photo_detect_en)
                cast_ium_vscreen_detect_start();
            break;
        case HCCAST_IUM_EVT_MIRROR_STOP:
            printf("%s(), line:%d. HCCAST_IUM_EVT_MIRROR_STOP\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_STOP;
#ifdef SUPPORT_HID
            cast_hid_stop();
#endif
            if (m_ium_photo_detect_en)
                cast_ium_vscreen_detect_stop();
            break;
        case HCCAST_IUM_EVT_SAVE_PAIR_DATA: //param1: buf; param2: length
        {
            char *pair_buf = (char *)param1;
            int len = (int)param2;
            if (len > 20 * 1024)
            {
                printf("%s %d: error \n", __func__, __LINE__);
                if (pair_buf)
                {
                    free(pair_buf);
                }

                return ;
            }

            data_mgr_ium_pdata_len_set(len);
            data_mgr_ium_pair_data_set(pair_buf);
            free(pair_buf);
            break;
        }
        case HCCAST_IUM_EVT_GET_PAIR_DATA: //param1: buf; param2: length
        {
            if (app_data->ium_pdata_len > 0)
            {
                char **pair_buf = (char **)param1;
                int *len = (int*)param2;
                if (pair_buf)
                {
                    char *buf = malloc(app_data->ium_pdata_len);
                    memcpy(buf, app_data->ium_pair_data, app_data->ium_pdata_len);
                    *pair_buf = buf;
                    if (len) *len = app_data->ium_pdata_len;
                }
            }

            break;
        }
        case HCCAST_IUM_EVT_NEED_USR_TRUST:
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_NEED_TRUST;
            break;
        case HCCAST_IUM_EVT_USR_TRUST_DEVICE:
            break;
        case HCCAST_IUM_EVT_CREATE_CONN_FAILED:
            break;
        case HCCAST_IUM_EVT_CANNOT_GET_AV_DATA:
            break;
        case HCCAST_IUM_EVT_UPG_DOWNLOAD_PROGRESS: //param1: data len; param2: file len

            if (um_start_upgrade == 0)
            {
                ctl_msg.msg_type = MSG_TYPE_IUM_START_UPGRADE;
                um_start_upgrade = 1;
            }
            else if (um_start_upgrade == 1)
            {
                got_data_len = (int)param1;
                total_data_len = (int)param2;
                ctl_msg.msg_type = MSG_TYPE_UPG_DOWNLOAD_PROGRESS;
                ctl_msg.msg_code = got_data_len * 100 / total_data_len;

                printf("HCCAST_IUM_EVT_UPG_DOWNLOAD_PROGRESS progress: %d\n", ctl_msg.msg_code);
            }

            break;
        case HCCAST_IUM_EVT_GET_UPGRADE_DATA: //param1: hccast_ium_upg_bo_t

            if (um_start_upgrade == 1)
            {
                pthread_t pid;
                pthread_attr_t attr;
                pthread_attr_init(&attr);
                pthread_attr_setstacksize(&attr, 0x2000);
                pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
                memcpy(&ium_upg_buf_info, param1, sizeof(ium_upg_buf_info));
                um_start_upgrade = 2;
                if (pthread_create(&pid, &attr, ium_burning_process, NULL) != 0)
                {
                    um_start_upgrade = 0;
                    cast_um_free_upg_buf();
                }

                pthread_attr_destroy(&attr);
            }

            break;
        case HCCAST_IUM_EVT_SAVE_UUID:
            memcpy(app_data->ium_uuid, param1, 37);
            data_mgr_ium_uuid_set(app_data->ium_uuid);
            break;
        case HCCAST_IUM_EVT_CERT_INVALID:
            printf("[%s],line:%d. HCCAST_IUM_EVT_CERT_INVALID\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_UM_INVALID_CERT;
            m_is_demo = true;
            break;
        case HCCAST_IUM_EVT_NO_DATA:
        {
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_NO_DATA;
            break;
        }
        case HCCAST_IUM_EVT_COPYRIGHT_PROTECTION:
        {
            ctl_msg.msg_type = MSG_TYPE_CAST_IUSB_COPYRIGHT_PROTECTION;
            break;
        }
        case HCCAST_IUM_EVT_GET_UPGRADE_BUF:
        {
            hccast_ium_upg_bi_t *bi = (hccast_ium_upg_bi_t *)param1;
            if (bi)
            {
                bi->buf = cast_um_alloc_upg_buf(bi->len);
            }
            break;
        }
        case HCCAST_IUM_EVT_SET_DIS_ASPECT:
            cast_api_ium_set_dis_aspect_mode();
            break;
        case HCCAST_IUM_EVT_GET_ROTATION_INFO:
            cast_api_ium_get_rotate_info((hccast_ium_screen_mode_t*)param1, (hccast_um_rotate_info_t*)param2);
            break;
        case HCCAST_IUM_EVT_HID_CERT_INVALID:
            printf("[%s],line:%d. HCCAST_IUM_EVT_HID_CERT_INVALID\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_UM_INVALID_CERT;
            m_hid_is_demo = true;
            break;
        case HCCAST_IUM_EVT_HIDM_CERT_INVALID:
            printf("[%s],line:%d. HCCAST_IUM_EVT_HIDM_CERT_INVALID\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_UM_INVALID_CERT;
            m_hidm_is_demo = true;
            break;
        case HCCAST_IUM_EVT_MIRROR_SCREEN_DETECT:
        {
            int vscreen;
            if (param1)
            {
                vscreen = *(unsigned long*)param1;
                cast_ium_screen_detect_handle(vscreen);
            }

            break;
        }    
        default:
            break;
    }

    if (0 != ctl_msg.msg_type)
    {
        api_control_send_msg(&ctl_msg);
    }
}

static void aum_event_process_cb(int event, void *param1, void *param2)
{
    control_msg_t ctl_msg = {0};
    int got_data_len;
    int total_data_len ;
    app_data_t* app_data = data_mgr_app_get();
    static int screen_lock = 0;
    static int need_unlock = 0;

    if ((HCCAST_AUM_EVT_GET_FLIP_MODE != event) \
        && (HCCAST_AUM_EVT_UPG_DOWNLOAD_PROGRESS != event) \
        && (HCCAST_AUM_EVT_GET_ROTATION_INFO != event))
        printf("aum event: %d\n", event);

    switch (event)
    {
        case HCCAST_AUM_EVT_DEVICE_ADD:
            printf("%s(), line:%d. HCCAST_AUM_EVT_DEVICE_ADD\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_AUM_DEV_ADD;
            um_start_upgrade = 0;
            hccast_um_param_get(&g_um_param);
            break;
        case HCCAST_AUM_EVT_DEVICE_REMOVE:
            break;
        case HCCAST_AUM_EVT_MIRROR_START:
            printf("%s(), line:%d. HCCAST_AUM_EVT_MIRROR_START\n", __func__, __LINE__);
            g_aum_full_screen = -1;
            screen_lock = 0;
            need_unlock = 0;
            ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_START;
#ifdef SUPPORT_HID
#ifdef SUPPORT_UM_SLAVE        
            cast_hid_start(CAST_HID_CHANNEL_AUMD);
#else
            cast_hid_start(CAST_HID_CHANNEL_AUMH);
#endif
#endif
            api_osd_off_time(1000);

            cast_api_set_volume(100);
            printf("%s set vol to 100\n", __func__);

            break;
        case HCCAST_AUM_EVT_MIRROR_STOP:
            ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_STOP;
#ifdef SUPPORT_HID
            cast_hid_stop();
#endif
            break;
        case HCCAST_AUM_EVT_IGNORE_NEW_DEVICE:
            break;
        case HCCAST_AUM_EVT_SERVER_MSG:
            break;
        case HCCAST_AUM_EVT_UPG_DOWNLOAD_PROGRESS:

            if (um_start_upgrade == 0)
            {
                ctl_msg.msg_type = MSG_TYPE_IUM_START_UPGRADE;
                um_start_upgrade = 1;
            }
            else if (um_start_upgrade == 1)
            {
                got_data_len = (int)param1;
                total_data_len = (int)param2;
                ctl_msg.msg_type = MSG_TYPE_UPG_DOWNLOAD_PROGRESS;
                ctl_msg.msg_code = got_data_len * 100 / total_data_len;

                printf("HCCAST_AUM_EVT_UPG_DOWNLOAD_PROGRESS progress: %d\n", ctl_msg.msg_code);
            }

            break;
        case HCCAST_AUM_EVT_GET_UPGRADE_DATA:

            if (um_start_upgrade == 1)
            {
                pthread_t pid;
                pthread_attr_t attr;
                pthread_attr_init(&attr);
                pthread_attr_setstacksize(&attr, 0x2000);
                pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
                memcpy(&aum_upg_buf_info, param1, sizeof(aum_upg_buf_info));
                um_start_upgrade = 2;
                if (pthread_create(&pid, &attr, aum_burning_process, NULL) != 0)
                {
                    um_start_upgrade = 0;
                    cast_um_free_upg_buf();
                }

                pthread_attr_destroy(&attr);
            }

            break;
        case HCCAST_AUM_EVT_SET_SCREEN_ROTATE:
            data_mgr_cast_rotation_set((int)param1);
            g_um_param.screen_rotate_en = (int)param1;
            break;
        case HCCAST_AUM_EVT_SET_AUTO_ROTATE:
            g_um_param.screen_rotate_auto = (int)param1;
            break;
        case HCCAST_AUM_EVT_SET_FULL_SCREEN:
            data_mgr_cast_full_screen_set((int)param1);
            g_um_param.full_screen_en = (int)param1;
            break;
        case HCCAST_AUM_EVT_GET_UPGRADE_BUF:
        {
            hccast_aum_upg_bi_t *bi = (hccast_aum_upg_bi_t *)param1;
            if (bi)
            {
                bi->buf = cast_um_alloc_upg_buf(bi->len);
            }
            break;
        }
        case HCCAST_AUM_EVT_SET_DIS_ASPECT:
            cast_api_aum_set_dis_aspect_mode((hccast_aum_screen_mode_t*)param1);
            break;
        case HCCAST_AUM_EVT_GET_ROTATION_INFO:
            cast_api_aum_get_rotate_info((hccast_aum_screen_mode_t*)param1, (hccast_um_rotate_info_t*)param2);
            if (need_unlock)
            {
                need_unlock = 0;
                screen_lock = 0;
                ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_SCREEN_UNLOCK;
            }
            break;
        case HCCAST_AUM_EVT_CERT_INVALID:
            printf("[%s],line:%d. HCCAST_AUM_EVT_CERT_INVALID\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_UM_INVALID_CERT;
            m_is_demo = true;
            break;
        case HCCAST_AUM_EVT_HID_CERT_INVALID:
            printf("[%s],line:%d. HCCAST_AUM_EVT_HID_CERT_INVALID\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_UM_INVALID_CERT;
            m_is_demo = true;
            break;
        case HCCAST_AUM_EVT_HIDM_CERT_INVALID:
            printf("[%s],line:%d. HCCAST_AUM_EVT_HIDM_CERT_INVALID\n", __func__, __LINE__);
            ctl_msg.msg_type = MSG_TYPE_UM_INVALID_CERT;
            m_hidm_is_demo = true;
            break;
        case HCCAST_AUM_EVT_SCREEN_LOCK:
        {
            unsigned int lock = (unsigned int)param1;
            if (lock == 0)
            {
                if (screen_lock)
                {
                    need_unlock = 1;
                }
            }
            else
            {
                if (!screen_lock)
                {
                    screen_lock = 1;
                    ctl_msg.msg_type = MSG_TYPE_CAST_AUSB_SCREEN_LOCK;
                }
            }
            break;
        }
        default:
            break;
    }
    if (0 != ctl_msg.msg_type)
    {
        api_control_send_msg(&ctl_msg);
    }
}

int cast_usb_mirror_init(void)
{
    hccast_um_param_t um_param = {0};

    if (hccast_um_init() < 0)
    {
        printf("%s(), line:%d. hccast_um_init() fail!\n", __func__, __LINE__);
        return API_FAILURE;
    }

    if (data_mgr_cast_rotation_get())
        um_param.screen_rotate_en = 1;
    else
        um_param.screen_rotate_en = 0;

    um_param.screen_rotate_auto = 1;
    um_param.full_screen_en = data_mgr_cast_full_screen_get();
    hccast_um_param_set(&um_param);

#ifdef SUPPORT_IUM
    hccast_ium_init(ium_event_process_cb);
#if defined(SUPPORT_HID_SINGLE_TOUCH) || defined(SUPPORT_HID_MULTI_TOUCH)
    hccast_ium_hid_init();
#ifdef SUPPORT_HID_MULTI_TOUCH
    hccast_ium_hidm_init();
#endif
#endif
#endif

#ifdef SUPPORT_AUM
#ifdef SUPPORT_UM_SLAVE
    hccast_aum_set_resolution(HCCAST_AUM_RES_AUTO);
    hccast_aum_init(aum_event_process_cb);
#endif
#if defined(SUPPORT_HID_SINGLE_TOUCH) || defined(SUPPORT_HID_MULTI_TOUCH)
    hccast_aum_hid_init();
#ifdef SUPPORT_HID_MULTI_TOUCH
    hccast_aum_hidm_init();
#endif
#endif
#endif

#ifdef SUPPORT_HID
#if defined(SUPPORT_HID_SINGLE_TOUCH)
    hccast_hid_init(HCCAST_HID_FEATURE_TOUCH_SINGLE, hccast_hid_callback_event, 0, 0);
#elif defined(SUPPORT_HID_MULTI_TOUCH)
    hccast_hid_init(HCCAST_HID_FEATURE_TOUCH_MULTI, hccast_hid_callback_event, 0, 0);
#else
    hccast_hid_init(HCCAST_HID_FEATURE_KEY_MOUSE, hccast_hid_callback_event, 0, 0);
#endif
#endif

    return API_SUCCESS;
}

int cast_usb_mirror_deinit(void)
{
    if (hccast_um_deinit() < 0)
        return API_FAILURE;
    else
        return API_SUCCESS;
}

int cast_usb_mirror_start(void)
{
    int ret;
    hccast_aum_param_t aum_param = {0};
    sys_data_t* sys_data = data_mgr_sys_get();
    app_data_t* app_data = data_mgr_app_get();
    char *udc_name = NULL;
    hccast_um_dev_type_e gadget_type = HCCAST_UM_DEV_IUM;
    int hid_type = 0;

    if (!g_um_frame_buf)
    {
        g_um_frame_buf = malloc(DEFAULT_FRM_SIZE);
        g_um_frame_size = DEFAULT_FRM_SIZE;
    }

    int np, port_num = -1;
    np = fdt_node_probe_by_path("/hcrtos/usb_slave_port");
    if (np >= 0)
    {
        fdt_get_property_u_32_index(np, "port_num", 0, &port_num);
    }

#ifdef SUPPORT_IUM
    hccast_ium_set_frm_buf(g_um_frame_buf, g_um_frame_size);

    ret = hccast_ium_start(app_data->ium_uuid, ium_event_process_cb);
    if (ret)
    {
        printf("%s(), line:%d. ret = %d\n", __func__, __LINE__, ret);
        return API_FAILURE;
    }
#endif

#ifdef SUPPORT_AUM
    strcat(aum_param.product_id, (char*)sys_data->product_id);//HCT-AT01
    sprintf(aum_param.fw_url, AUM_UPG_URL, (char*)sys_data->product_id);
    strcat(aum_param.apk_url, AUM_APK_URL);
    strcat(aum_param.aoa_desc, "ElfCast-Screen_Mirror");
    aum_param.fw_version = (unsigned int)sys_data->firmware_version;

    hccast_aum_set_frm_buf(g_um_frame_buf, g_um_frame_size);
    ret = hccast_aum_start(&aum_param, aum_event_process_cb);
    if (ret)
    {
        printf("%s(), line:%d. ret = %d\n", __func__, __LINE__, ret);
        return API_FAILURE;
    }
#endif

#ifdef SUPPORT_HID
    hid_type = 1;
    cast_hid_probe();
    if (hid_type > 0)
    {
        gadget_type = HCCAST_UM_DEV_IUM_HID;
        hccast_ium_set_hid_onoff(1);
        hccast_aum_hid_enable(1);
    }
#endif

#ifdef SUPPORT_UM_SLAVE
    if ((0 == port_num) || (1 == port_num))
    {
        g_slave_port = port_num;
    }
    else
    {
        g_slave_port = 0;
    }
    udc_name = get_udc_name(g_slave_port);

#if defined(SUPPORT_AUM) && defined(SUPPORT_UAC_GADGET)
    if (hid_type > 0)
    {
        gadget_type = HCCAST_UM_DEV_IUM_UAC_HID;
    }
    else
    {
        gadget_type = HCCAST_UM_DEV_IUM_UAC;
    }
    hccast_aum_slave_start(g_slave_port, udc_name, gadget_type);
#endif

#ifdef SUPPORT_IUM
    hccast_ium_slave_start(g_slave_port, udc_name, gadget_type);
#endif
#endif

    return API_SUCCESS;
}

int cast_usb_mirror_stop(void)
{
#ifdef SUPPORT_HID
    cast_hid_release();
#endif

#ifdef SUPPORT_IUM
    hccast_ium_stop();
#ifdef SUPPORT_UM_SLAVE
    if ((0 == g_slave_port) || (1 == g_slave_port))
    {
        hccast_ium_slave_stop(g_slave_port);
    }
#endif
    hccast_ium_set_frm_buf(NULL, 0);
#endif

#ifdef SUPPORT_AUM
#ifdef SUPPORT_UM_SLAVE
    if ((0 == g_slave_port) || (1 == g_slave_port))
    {
        hccast_aum_slave_stop(g_slave_port);
    }
#endif
    hccast_aum_stop();
    hccast_aum_set_frm_buf(NULL, 0);

#endif

    cast_um_free_upg_buf();

    if (g_um_frame_buf)
    {
        free(g_um_frame_buf);
        g_um_frame_buf = NULL;
        g_um_frame_size = 0;
    }

    return API_SUCCESS;
}
#endif

int cast_init(void)
{
    hccast_scene_init();
    api_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);
    return API_SUCCESS;
}

int cast_deinit(void)
{
#ifdef USBMIRROR_SUPPORT
    cast_usb_mirror_stop();
    cast_usb_mirror_deinit();
#endif

    return API_SUCCESS;
}

bool cast_is_demo(void)
{
    return m_is_demo;
}

bool cast_hid_is_demo(void)
{
    return m_hid_is_demo;
}

bool cast_hidm_is_demo(void)
{
    return m_hidm_is_demo;
}
