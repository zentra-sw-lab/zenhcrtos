#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <stdint.h>
#include <fcntl.h>

#include <hudi/hudi_com.h>
#include <hudi/hudi_vdec.h>
#include <hudi/hudi_audsink.h>
#include <hudi/hudi_snd.h>
#include <hudi/hudi_adec.h>
#include <hudi/hudi_avsync.h>
#include <hudi/hudi_display.h>

#include <hccast_com.h>
#include <hccast_log.h>
#include <hccast_av.h>
#include <hccast_sys.h>

#ifdef __linux__
#include <sys/prctl.h>
#else
#include <miracast/hcp2p_api.h>
#endif

#include <hccast_hclink.h>
#include "hccast_hclink_avplayer.h"

#ifndef ES_FOURCC
#define ES_FOURCC(A, B, C, D) (((uint32_t) A) | (((uint32_t) B)<<8) | (((uint32_t) C)<<16) | (((uint32_t) D)<<24) )
#endif

static hccast_hclink_screen_mode_t g_p2p_screen_mode;
static unsigned int g_video_format = 0; // 0-h264, 1-mjpeg
static unsigned int g_video_width = 0;
static unsigned int g_video_height = 0;
static unsigned int g_vfeed_cnt = 0;
static unsigned int g_vfeed_len = 0;
static unsigned int g_afeed_cnt = 0;
static unsigned int g_afeed_len = 0;
static int g_vdec_started = 0;
static int g_audio_started = 0;
static int g_dis_backup = 0;
static hccast_hclink_video_config_t g_video_config = {0};
static int g_hclink_service_type = 0;

static hudi_handle g_vdec_hdl = NULL;
static hudi_handle g_adec_hdl = NULL;
static hudi_handle g_dis_hdl = NULL;

static pthread_mutex_t g_aspect_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_vdec_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_adec_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_stat_mutex = PTHREAD_MUTEX_INITIALIZER;

static uint8_t g_es_dump_en = 0;
static char g_es_dump_folder[64] = {0};
static unsigned int g_es_dump_cnt = 0;
static FILE *g_es_vfp = NULL;

extern hccast_hclink_evt_notifer g_hclink_evt_notifer;

static void *hccast_hclink_player_state_timer(void *args)
{
    struct vdec_decore_status stat;

    while (g_vdec_started)
    {
        pthread_mutex_lock(&g_vdec_mutex);
        if (g_vdec_hdl)
        {
            hudi_vdec_stat_get(g_vdec_hdl, &stat);
        }
        pthread_mutex_unlock(&g_vdec_mutex);

        hccast_log(LL_NOTICE, "[FEED] V(%d:%d) A(%d:%d) FPS(%d:%d)\n", g_vfeed_cnt, g_vfeed_len,
                   g_afeed_cnt, g_afeed_len, 0, stat.frames_decoded);
        g_vfeed_cnt = 0;
        g_vfeed_len = 0;
        g_afeed_cnt = 0;
        g_afeed_len = 0;

        pthread_mutex_unlock(&g_stat_mutex);

        sleep(2);
    }

    return NULL;
}

static int _hccast_hclink_video_pbp_mode_drv_translate(unsigned int mode)
{
    video_pbp_mode_e pbp_mode = VIDEO_PBP_OFF;

    switch (mode)
    {
        case HCCAST_HCLINK_VIDEO_PBP_OFF:
            pbp_mode = VIDEO_PBP_OFF;
            break;
        case HCCAST_HCLINK_VIDEO_PBP_2P_ON:
            pbp_mode = VIDEO_PBP_2P_ON;
            break;
        case HCCAST_HCLINK_VIDEO_PBP_MULTI_SCREEN_ON:
            pbp_mode = VIDEO_PBP_MULTI_SCREEN_ON;
            break;    
    }

    return pbp_mode;
}

static int _hccast_hclink_video_dis_type_drv_translate(unsigned int mode)
{
    dis_type_e dis_type = DIS_TYPE_HD;

    switch (mode)
    {
        case HCCAST_HCLINK_VIDEO_DIS_TYPE_HD:
            dis_type = DIS_TYPE_HD;
            break;
        case HCCAST_HCLINK_VIDEO_DIS_TYPE_UHD:
            dis_type = DIS_TYPE_UHD;
            break;
    }

    return dis_type;
}

static int _hccast_hclink_video_dis_layer_drv_translate(unsigned int mode)
{
    dis_layer_e dis_layer = DIS_LAYER_MAIN;

    switch (mode)
    {
        case HCCAST_HCLINK_VIDEO_DIS_LAYER_MAIN:
            dis_layer = DIS_LAYER_MAIN;
            break;
        case HCCAST_HCLINK_VIDEO_DIS_LAYER_AUXP:
            dis_layer = DIS_LAYER_AUXP;
            break;
    }

    return dis_layer;
}

static int _hccast_hclink_video_pbp_screen_drv_translate(unsigned int pbp_screen)
{
    video_pbp_screen_e drv_pbp_screen = VIDEO_PBP_SCREEN_ALL;

    switch (pbp_screen)
    {
        case HCCAST_HCLINK_VIDEO_PBP_SCREEN_ALL:
            drv_pbp_screen = VIDEO_PBP_SCREEN_ALL;
            break;
        case HCCAST_HCLINK_VIDEO_PBP_SCREEN_PRIMARY:
            drv_pbp_screen = VIDEO_PBP_SCREEN_PRIMARY;
            break;
        case HCCAST_HCLINK_VIDEO_PBP_SCREEN_SECONDARY:
            drv_pbp_screen = VIDEO_PBP_SCREEN_SECONDARY;
            break;        
    }

    return drv_pbp_screen;
}

static int _hccast_hclink_rotate_drv_translate(unsigned int rotate)
{
    rotate_type_e drv_rotate_angle = 0;

    switch (rotate)
    {
        case HCCAST_HCLINK_SCREEN_ROTATE_0:
            drv_rotate_angle = ROTATE_TYPE_0;
            break;
        case HCCAST_HCLINK_SCREEN_ROTATE_90:
            drv_rotate_angle = ROTATE_TYPE_90;
            break;
        case HCCAST_HCLINK_SCREEN_ROTATE_180:
            drv_rotate_angle = ROTATE_TYPE_180;
            break;
        case HCCAST_HCLINK_SCREEN_ROTATE_270:
            drv_rotate_angle = ROTATE_TYPE_270;
            break;
        default:
            drv_rotate_angle = ROTATE_TYPE_0;
            break;
    }

    return drv_rotate_angle;
}

int _hccast_hclink_flip_drv_translate(unsigned int flip)
{
    mirror_type_e drv_flip = 0;

    switch (flip)
    {
        case HCCAST_HCLINK_SCREEN_FLIP_NONE:
            drv_flip = MIRROR_TYPE_NONE;
            break;
        case HCCAST_HCLINK_SCREEN_FLIP_LEFTRIGHT:
            drv_flip = MIRROR_TYPE_LEFTRIGHT;
            break;
        case HCCAST_HCLINK_SCREEN_FLIP_UPDOWN:
            drv_flip = MIRROR_TYPE_UPDOWN;
            break;
        default:
            drv_flip = MIRROR_TYPE_NONE;
            break;
    }

    return drv_flip;
}

static void _hccast_hclink_get_rotate_info(hccast_hclink_rotate_info_t *rotate_info)
{
    hccast_hclink_event_args_u *parg = NULL;
    hccast_hclink_event_args_u m_evt_arg = {0};

    if (g_hclink_evt_notifer)
    {
        parg = &m_evt_arg;
        m_evt_arg.rotation.screen_mode.mode = g_p2p_screen_mode.mode;
        m_evt_arg.rotation.screen_mode.screen_height = g_p2p_screen_mode.screen_height;
        m_evt_arg.rotation.screen_mode.screen_width = g_p2p_screen_mode.screen_width;
        m_evt_arg.rotation.screen_mode.video_height = g_p2p_screen_mode.video_height;
        m_evt_arg.rotation.screen_mode.video_width = g_p2p_screen_mode.video_width;
        g_hclink_evt_notifer(HCCAST_HCLINK_EVT_GET_ROTATION_INFO, parg);
        memcpy(rotate_info, &m_evt_arg.rotation.rotate_info, sizeof(hccast_hclink_rotate_info_t));
    }
}

static int _hccast_hclink_get_deview_info(hccast_hclink_deview_t *deview_info)
{
    hccast_hclink_event_args_u *parg = NULL;
    hccast_hclink_event_args_u m_evt_arg = {0};

    if (g_hclink_evt_notifer)
    {
        parg = &m_evt_arg;
        m_evt_arg.deview.screen_mode.mode = g_p2p_screen_mode.mode;
        m_evt_arg.deview.screen_mode.screen_height = g_p2p_screen_mode.screen_height;
        m_evt_arg.deview.screen_mode.screen_width = g_p2p_screen_mode.screen_width;
        m_evt_arg.deview.screen_mode.video_height = g_p2p_screen_mode.video_height;
        m_evt_arg.deview.screen_mode.video_width = g_p2p_screen_mode.video_width;
        g_hclink_evt_notifer(HCCAST_HCLINK_EVT_GET_DEVIEW_INFO, parg);
        memcpy(deview_info, &m_evt_arg.deview.deview_info, sizeof(hccast_hclink_deview_t));
    }

    return 0;
}

static int _hccast_hclink_get_video_config(hccast_hclink_video_config_t *video_config)
{
    if (video_config)
    {
        memcpy(video_config, &g_video_config, sizeof(hccast_hclink_video_config_t));
    }

    return 0;
}

static void hccast_hclink_video_aspect_set()
{
    hccast_hclink_event_args_u *parg = NULL;
    hccast_hclink_event_args_u m_evt_arg = {0};

    pthread_mutex_lock(&g_aspect_mutex);

    if (g_hclink_evt_notifer)
    {
        parg = &m_evt_arg;
        m_evt_arg.screen_mode.mode = g_p2p_screen_mode.mode;
        m_evt_arg.screen_mode.screen_height = g_p2p_screen_mode.screen_height;
        m_evt_arg.screen_mode.screen_width = g_p2p_screen_mode.screen_width;
        m_evt_arg.screen_mode.video_height = g_p2p_screen_mode.video_height;
        m_evt_arg.screen_mode.video_width = g_p2p_screen_mode.video_width;
        g_hclink_evt_notifer(HCCAST_HCLINK_EVT_SET_DIS_ASPECT, parg);
    }

    pthread_mutex_unlock(&g_aspect_mutex);
}

static void hccast_hclink_video_restart()
{
    struct video_config vdec_config;
    hccast_hclink_deview_t deview = {0};
    hccast_hclink_video_config_t video_config = {0};

    hccast_log(LL_DEBUG, "[%s - %d]\n", __func__, __LINE__);

    pthread_mutex_lock(&g_vdec_mutex);

    if (g_vdec_hdl)
    {
        hudi_vdec_close(g_vdec_hdl, 1);
        g_vdec_hdl = NULL;
        if (g_dis_hdl)
        {
            hudi_display_pic_backup(g_dis_hdl, DIS_TYPE_HD, DIS_LAYER_MAIN);
            g_dis_backup = 1;
        }
    }

    _hccast_hclink_get_deview_info(&deview);
    _hccast_hclink_get_video_config(&video_config);

    memset(&vdec_config, 0, sizeof(struct video_config));
    if (g_video_format)
    {
        vdec_config.codec_id = HC_AVCODEC_ID_MJPEG;
        vdec_config.codec_tag = ES_FOURCC('v', 'i', 'd', 'l');
        //vdec_config.img_dis_mode = IMG_DIS_FULLSCREEN;
        vdec_config.scan_type = YUV420_YH2V2;
        vdec_config.pic_width = g_p2p_screen_mode.video_width;
        vdec_config.pic_height = g_p2p_screen_mode.video_height;
        vdec_config.quick_mode = 3;
        printf("mjpeg res: %dx%d\n", vdec_config.pic_width, vdec_config.pic_height);
    }
    else
    {
        vdec_config.codec_id = HC_AVCODEC_ID_H264;
        vdec_config.pic_width = 1920;
        vdec_config.pic_height = 1080;
        vdec_config.quick_mode = 2;
    }

    vdec_config.sync_mode = AVSYNC_TYPE_UPDATESTC;
    vdec_config.decode_mode = VDEC_WORK_MODE_KSHM;
    vdec_config.pixel_aspect_x = 1;
    vdec_config.pixel_aspect_y = 1;
    vdec_config.preview = 0;
    vdec_config.extradata_size = 0;
    vdec_config.frame_rate = 60 * 1000;
    vdec_config.rotate_enable = 1;
    vdec_config.kshm_size = 0x400000;
    vdec_config.pbp_mode = _hccast_hclink_video_pbp_mode_drv_translate(video_config.video_pbp_mode);
    vdec_config.dis_type = _hccast_hclink_video_dis_type_drv_translate(video_config.video_dis_type);
    vdec_config.dis_layer = _hccast_hclink_video_dis_layer_drv_translate(video_config.video_dis_layer);
    if (VIDEO_PBP_MULTI_SCREEN_ON == vdec_config.pbp_mode) {
        vdec_config.multi_screen = _hccast_hclink_video_pbp_screen_drv_translate(video_config.video_pbp_screen);
        vdec_config.multi_screen_cfg = true;
    }

    if (deview.deview_en == 1)
    {
        vdec_config.preview = 1;
        vdec_config.src_area.x = deview.src_rect.x;
        vdec_config.src_area.y = deview.src_rect.y;
        vdec_config.src_area.w = deview.src_rect.w;
        vdec_config.src_area.h = deview.src_rect.h;

        vdec_config.dst_area.x = deview.dst_rect.x;
        vdec_config.dst_area.y = deview.dst_rect.y;
        vdec_config.dst_area.w = deview.dst_rect.w;
        vdec_config.dst_area.h = deview.dst_rect.h;
    }

    if (0 != hudi_vdec_open(&g_vdec_hdl, &vdec_config))
    {
        hccast_log(LL_ERROR, "Open vdec fail\n");
        pthread_mutex_unlock(&g_vdec_mutex);
        return;
    }

    hudi_vdec_masaic_mode_set(g_vdec_hdl, 2);
    hudi_vdec_start(g_vdec_hdl);

    pthread_mutex_unlock(&g_vdec_mutex);
}

int hccast_hclink_video_open()
{
    struct video_config vdec_config;
    pthread_t tid;
    char path[128] = {0};
    pthread_attr_t thread_attr;
    hccast_hclink_deview_t deview = {0};
    hccast_hclink_video_config_t video_config = {0};

    hccast_log(LL_NOTICE, "[%s - %d]\n", __func__, __LINE__);

#ifdef HC_RTOS
    vTaskEnableGlobalTimeSlice();
    vTaskSetGlobalTimeSlice(1);
#endif

    hccast_sys_enter_cpu_freq_gov_mode();

    pthread_mutex_lock(&g_vdec_mutex);
    if (g_vdec_started)
    {
        hccast_log(LL_WARNING, "Warning: p2p video has been started!\n");
    }

    if (g_vdec_hdl)
    {
        hudi_vdec_close(g_vdec_hdl, 0);
        g_vdec_hdl = NULL;
    }

    g_video_width = 0;
    g_video_height = 0;
    _hccast_hclink_get_deview_info(&deview);
    _hccast_hclink_get_video_config(&video_config);

    memset(&vdec_config, 0, sizeof(struct video_config));

    if (g_video_format)
    {
        vdec_config.codec_id = HC_AVCODEC_ID_MJPEG;
        vdec_config.codec_tag = ES_FOURCC('v', 'i', 'd', 'l');
        //vdec_config.img_dis_mode = IMG_DIS_FULLSCREEN;
        vdec_config.scan_type = YUV420_YH2V2;
        vdec_config.pic_width = g_p2p_screen_mode.video_width;
        vdec_config.pic_height = g_p2p_screen_mode.video_height;
        vdec_config.quick_mode = 3;
        hccast_log(LL_NOTICE, "mjpeg res: %dx%d\n", vdec_config.pic_width, vdec_config.pic_height);
    }
    else
    {
        vdec_config.codec_id = HC_AVCODEC_ID_H264;
        vdec_config.pic_width = 1920;
        vdec_config.pic_height = 1080;
        vdec_config.quick_mode = 2;
    }

    vdec_config.sync_mode = AVSYNC_TYPE_UPDATESTC;
    vdec_config.decode_mode = VDEC_WORK_MODE_KSHM;
    vdec_config.pixel_aspect_x = 1;
    vdec_config.pixel_aspect_y = 1;
    vdec_config.preview = 0;
    vdec_config.extradata_size = 0;
    vdec_config.frame_rate = 60 * 1000;
    vdec_config.rotate_enable = 1;
    vdec_config.kshm_size = 0x400000;
    vdec_config.pbp_mode = _hccast_hclink_video_pbp_mode_drv_translate(video_config.video_pbp_mode);
    vdec_config.dis_type = _hccast_hclink_video_dis_type_drv_translate(video_config.video_dis_type);
    vdec_config.dis_layer = _hccast_hclink_video_dis_layer_drv_translate(video_config.video_dis_layer);
    if (VIDEO_PBP_MULTI_SCREEN_ON == vdec_config.pbp_mode) {
        vdec_config.multi_screen = _hccast_hclink_video_pbp_screen_drv_translate(video_config.video_pbp_screen);
        vdec_config.multi_screen_cfg = true;
    }

    if (deview.deview_en == 1)
    {
        vdec_config.preview = 1;
        vdec_config.src_area.x = deview.src_rect.x;
        vdec_config.src_area.y = deview.src_rect.y;
        vdec_config.src_area.w = deview.src_rect.w;
        vdec_config.src_area.h = deview.src_rect.h;

        vdec_config.dst_area.x = deview.dst_rect.x;
        vdec_config.dst_area.y = deview.dst_rect.y;
        vdec_config.dst_area.w = deview.dst_rect.w;
        vdec_config.dst_area.h = deview.dst_rect.h;
    }

    if (0 != hudi_vdec_open(&g_vdec_hdl, &vdec_config))
    {
        hccast_log(LL_ERROR, "hudi vdec open fail\n");
        pthread_mutex_unlock(&g_vdec_mutex);
        return -1;
    }

    hudi_vdec_masaic_mode_set(g_vdec_hdl, 2);                  
    hudi_vdec_start(g_vdec_hdl);

    hccast_hclink_video_aspect_set();

    if (!g_dis_hdl)
    {
        hudi_display_open(&g_dis_hdl);
    }

    g_vdec_started = 1;

    pthread_attr_init(&thread_attr);
    pthread_attr_setdetachstate(&thread_attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&tid, &thread_attr, hccast_hclink_player_state_timer, NULL);

    pthread_attr_destroy(&thread_attr);

    if (g_es_dump_en)
    {
        sprintf(path, "%s/p2p-%d.h264", g_es_dump_folder, g_es_dump_cnt);
        g_es_dump_cnt ++;

        g_es_vfp = fopen(path, "w+");
    }
    pthread_mutex_unlock(&g_vdec_mutex);
    return 0;
}

void hccast_hclink_video_close()
{
    hccast_log(LL_DEBUG, "[%s - %d]\n", __func__, __LINE__);

#ifdef HC_RTOS
    vTaskDisableGlobalTimeSlice();
#endif

    hccast_sys_leave_cpu_freq_gov_mode();

    pthread_mutex_lock(&g_vdec_mutex);
    if (g_es_vfp)
    {
        fflush(g_es_vfp);
        fclose(g_es_vfp);
        g_es_vfp = NULL;
    }

    if (!g_vdec_started)
    {
        hccast_log(LL_DEBUG, "[%s - %d] video has been close.\n", __func__, __LINE__);
        pthread_mutex_unlock(&g_vdec_mutex);
        return ;
    }

    if (g_vdec_hdl)
    {
        hudi_vdec_close(g_vdec_hdl, 0);
        g_vdec_hdl = NULL;
    }

    if (g_dis_backup && g_dis_hdl)
    {
        hudi_display_pic_free(g_dis_hdl, DIS_TYPE_HD, DIS_LAYER_MAIN);
    }

    if (g_dis_hdl)
    {
        hudi_display_close(g_dis_hdl);
        g_dis_hdl = NULL;
    }

    memset(&g_p2p_screen_mode, 0, sizeof(g_p2p_screen_mode));
    g_vdec_started = 0;
    g_video_width = 0;
    g_video_height = 0;
    g_video_format = 0;
    g_hclink_service_type = 0;
    pthread_mutex_unlock(&g_vdec_mutex);
}

int hccast_hclink_video_feed(unsigned char *data, unsigned int len,
                                unsigned long long pts, int last_slice,
                                unsigned int width, unsigned int height)
{
    AvPktHd packet;
    hccast_hclink_rotate_info_t rotate_info = {0};
    hccast_hclink_video_config_t video_config = {0};
    int need_restart_decoder = 0;
    int resolution_changed = 0;
    unsigned char data_aux[5];

    if (g_es_vfp)
        fwrite(data, 1, len, g_es_vfp);

    if (!g_vdec_started)
    {
        hccast_log(LL_WARNING, "Video is not started\n");
        return -1;
    }

    pthread_mutex_lock(&g_stat_mutex);
    g_vfeed_cnt ++;
    g_vfeed_len += len;
    pthread_mutex_unlock(&g_stat_mutex);

    pthread_mutex_lock(&g_vdec_mutex);
    if (!g_vdec_hdl)
    {
        pthread_mutex_unlock(&g_vdec_mutex);
        return -1;
    }

    _hccast_hclink_get_rotate_info(&rotate_info);
    _hccast_hclink_get_video_config(&video_config);

    memset(&packet, 0, sizeof(packet));
    packet.dur = 0;
    packet.size = len;
    packet.flag = AV_PACKET_ES_DATA;
    packet.pts = pts;
    packet.video_rotate_mode = _hccast_hclink_rotate_drv_translate(rotate_info.rotate_angle);
    packet.video_mirror_mode = _hccast_hclink_flip_drv_translate(rotate_info.flip_mode);
    packet.multi_screen = _hccast_hclink_video_pbp_screen_drv_translate(video_config.video_pbp_screen);
    hudi_vdec_feed(g_vdec_hdl, data, &packet);

    if (last_slice && !g_video_format)
    {
        data_aux[0] = 0x00;
        data_aux[1] = 0x00;
        data_aux[2] = 0x00;
        data_aux[3] = 0x01;
        data_aux[4] = 0x09;
        packet.size = 5;
        hudi_vdec_feed(g_vdec_hdl, data_aux, &packet);
    }

    pthread_mutex_unlock(&g_vdec_mutex);

    return 0;
}

void hccast_hclink_video_rotate_set(int rotate_en)
{
    hccast_hclink_video_aspect_set();
}

void hccast_hclink_video_mode_set(void)
{
    hccast_hclink_video_aspect_set();
}

void hccast_hclink_screen_mode_set(hccast_hclink_screen_mode_t *screen_mode)
{
    memcpy(&g_p2p_screen_mode, screen_mode, sizeof(g_p2p_screen_mode));

    if (g_vdec_hdl)
    {
        hccast_hclink_video_restart();
        hccast_hclink_video_aspect_set();
    }
}

int hccast_hclink_audio_open()
{
    struct audio_config macfg;
    unsigned int audsink = AUDSINK_SND_DEVBIT_I2SO;
    unsigned int audio_disable = 0;

    hccast_log(LL_NOTICE, "[%s - %d]\n", __func__, __LINE__);

    hccast_com_audsink_get(&audsink);
    hccast_com_audio_disable_get(&audio_disable);
    pthread_mutex_lock(&g_adec_mutex);
    if (audio_disable)
    {
        pthread_mutex_unlock(&g_adec_mutex);       
        return -1;
    }
    
    if (g_audio_started)
    {
        hccast_log(LL_WARNING, "Warning: Audio has been started!\n");
        pthread_mutex_unlock(&g_adec_mutex);
        return -1;
    }

    if (g_adec_hdl)
    {
        hudi_adec_close(g_adec_hdl);
        g_adec_hdl = NULL;
    }

    memset(&macfg, 0, sizeof(struct audio_config));
    macfg.codec_id = HC_AVCODEC_ID_PCM_S16LE;
    macfg.sync_mode = AVSYNC_TYPE_FREERUN;
    macfg.bits_per_coded_sample = 16;
    macfg.channels = 2;
    macfg.sample_rate = 44100;
    macfg.audio_flush_thres = 200;
    macfg.kshm_size = 0xa0000;
    macfg.snd_devs = audsink;

    if (0 != hudi_adec_open(&g_adec_hdl, &macfg))
    {
        pthread_mutex_unlock(&g_adec_mutex);
        return -1;
    }

    if (0 != hudi_adec_start(g_adec_hdl))
    {
        hudi_adec_close(g_adec_hdl);
        g_adec_hdl = NULL;
        pthread_mutex_unlock(&g_adec_mutex);
        return -1;
    }

    g_audio_started = 1;

    pthread_mutex_unlock(&g_adec_mutex);

    return 0;
}

void hccast_hclink_audio_close()
{
    hccast_log(LL_DEBUG, "[%s - %d]\n", __func__, __LINE__);

    pthread_mutex_lock(&g_adec_mutex);
    if (!g_audio_started)
    {
        hccast_log(LL_DEBUG, "[%s - %d] audio has been close.\n", __func__, __LINE__);
        pthread_mutex_unlock(&g_adec_mutex);
        return ;
    }

    if (g_adec_hdl)
    {
        hudi_adec_close(g_adec_hdl);
        g_adec_hdl = NULL;
    }

    g_audio_started = 0;
    pthread_mutex_unlock(&g_adec_mutex);
}

int hccast_hclink_audio_feed(unsigned char *buf, int length, unsigned long long pts)
{
    AvPktHd pkt;
    unsigned int audio_disable = 1;
    int ret = 0;

    hccast_com_audio_disable_get(&audio_disable);
    if (audio_disable)
    {
        return -1;
    }

    pthread_mutex_lock(&g_adec_mutex);
    if (!g_audio_started )
    {
        hccast_log(LL_NOTICE, "Audio is not started\n");
        pthread_mutex_unlock(&g_adec_mutex);
        return -1;
    }

    pthread_mutex_lock(&g_stat_mutex);
    g_afeed_cnt ++;
    g_afeed_len += length;
    pthread_mutex_unlock(&g_stat_mutex);

    if (!g_adec_hdl)
    {
        pthread_mutex_unlock(&g_adec_mutex);
        return -1;
    }

    memset(&pkt, 0, sizeof(AvPktHd));
    pkt.pts = pts;
    pkt.dur = 0;
    pkt.size = length;
    pkt.flag = AV_PACKET_ES_DATA;
    ret = hudi_adec_feed(g_adec_hdl, buf, &pkt);

    pthread_mutex_unlock(&g_adec_mutex);

    return ret;
}

int hccast_hclink_es_dump_start(char *folder)
{
    memset(g_es_dump_folder, 0, 64);
    strcat(g_es_dump_folder, folder);
    g_es_dump_en = 1;

    return 0;
}

int hccast_hclink_es_dump_stop()
{
    g_es_dump_en = 0;

    return 0;
}

int hccast_hclink_video_config_set(hccast_hclink_video_config_t *video_config)
{
    if (video_config)
    {
        memcpy(&g_video_config, video_config, sizeof(hccast_hclink_video_config_t));
    }

    return 0;
}

void hccast_hclink_video_format_set(unsigned int format)
{
    g_video_format = (unsigned int)format;
}

void hccast_hclink_service_type_set(int type)
{
    g_hclink_service_type = type;
}

int hccast_hclink_reset_video(void)
{
    hccast_hclink_param_t hclink_param;

    if (g_vdec_started)
    {
        hccast_hclink_param_get(&hclink_param);

        if (g_hclink_service_type == 0)
        {
            hcp2p_setting_t hcp2p_setting;
            hcp2p_setting.auto_rotate = hclink_param.screen_rotate_auto;
            hcp2p_setting.full_screen = hclink_param.full_screen_en;
            hcp2p_setting.screen_rotate = hclink_param.screen_rotate;
            hcp2p_setting_change(&hcp2p_setting);
        }
    }

    return 0;
}
