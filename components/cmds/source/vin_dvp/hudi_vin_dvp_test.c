#include <fcntl.h>
#include <unistd.h>
#include <kernel/vfs.h>
#include <stdio.h>
#include <kernel/io.h>
#include <getopt.h>
#include <malloc.h>
#include <sys/mman.h>
#include <kernel/lib/console.h>
#include <kernel/completion.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/vindvp.h>
#include <hcuapi/tvtype.h>
#include <hcuapi/vidmp.h>
#include <hudi/hudi_vindvp.h>
#include <stdlib.h>

static struct completion video_read_task_completion;
static bool video_stop_read = 0;
static struct kshm_info video_read_hdl = { 0 };
static enum VINDVP_VIDEO_DATA_PATH vpath = VINDVP_VIDEO_TO_DE;
static unsigned int rotate_mode = ROTATE_TYPE_0;
static unsigned int mirror_mode = MIRROR_TYPE_NONE;
static enum TVTYPE tv_sys = TV_NTSC;
static bool vin_dvp_started = false;
static unsigned int combine_mode = VINDVP_COMBINED_MODE_DISABLE;
static bool creat_read_task = false;
static  enum VINDVP_BG_COLOR bg_color = VINDVP_BG_COLOR_BLACK;
static int stop_mode = 0;
static int port = 0;
static int dev_index = 0;
static struct vindvp_to_kshm_setting to_kshm_setting = { 0 };
static vdec_dis_rect_t g_dis_rect = { {0,0,1920,1080},{0,0,1920,1080} };
static unsigned int g_preview = false;
static video_pbp_mode_e g_pbp_mode = 0;
static dis_type_e vindvp_dis_type = DIS_TYPE_HD;
static enum DIS_LAYER vindvp_dis_layer = DIS_LAYER_MAIN;

static hudi_handle g_vin_hdl = NULL;

static void vin_dvp_video_read_thread(void *args)
{
    struct kshm_info *hdl = (struct kshm_info *)args;
    AvPktHd hdr = { 0 };
    uint8_t *data = malloc(1024 * 1024);

    printf("video_read_thread run```\n");
    while(!video_stop_read)
    {
        while(kshm_read(hdl , &hdr , sizeof(AvPktHd)) != sizeof(AvPktHd) && !video_stop_read)
        {
            //printf("read audio hdr from kshm err\n");
            usleep(20 * 1000);
        }
        printf("pkt size 0x%x, flag %d\n" , (int)hdr.size , (int)hdr.flag);

        data = realloc(data , hdr.size);
        while(kshm_read(hdl , data , hdr.size) != hdr.size && !video_stop_read)
        {
            //printf("read audio data from kshm err\n");
            usleep(20 * 1000);
        }
        printf("data: 0x%x\n" , (unsigned int)data);
    }
    usleep(1000);

    if(data)
        free(data);

    complete(&video_read_task_completion);
    vTaskSuspend(NULL);
}
static int hudi_vin_dvp_set_to_kshm_setting(int argc , char *argv[])
{
    int opt;
    opterr = 0;
    optind = 0;
    bool rotate_enable = false;
    bool scale_enable = false;
    enum ROTATE_TYPE rotate_mode = 0;
    int scaled_width = 0;
    int scaled_height = 0;
    enum VINDVP_TO_KSHM_SCALE_MODE scale_mode = 0;
    enum VIDDEC_SCALE_FACTOR scale_factor = 0;
    bool snapshot_enable = false;
    while ((opt = getopt(argc , argv , "r:s:f:w:h:v:")) != EOF)
    {
        switch (opt)
        {
            case 'r':
                if (atoi(optarg) != 0)
                {
                    rotate_enable = 1;
                    rotate_mode = atoi(optarg);
                }
                break;
            case 's':
                if (atoi(optarg) == 1)
                {
                    scale_enable = true;
                    scale_mode = VIN_DVP_TO_KSHM_SCALE_BY_FACTOR;
                }
                else if (atoi(optarg) == 2)
                {
                    scale_enable = true;
                    scale_mode = VIN_DVP_TO_KSHM_SCALE_BY_SIZE;
                }
                break;
            case 'f':
                scale_factor = atoi(optarg);
                break;
            case 'w':
                scaled_width = atoi(optarg);
                break;
            case 'h':
                scaled_height = atoi(optarg);
                break;
            case 'v':
                snapshot_enable = atoi(optarg);
                break;
            default:
                break;
        }
    }
    to_kshm_setting.rotate_enable = rotate_enable;
    to_kshm_setting.scale_enable = scale_enable;
    to_kshm_setting.rotate_mode = rotate_mode;
    to_kshm_setting.scale_mode = scale_mode;
    if (scale_mode == VIN_DVP_TO_KSHM_SCALE_BY_FACTOR)
    {
        to_kshm_setting.scale_factor = scale_factor;
    }
    else
    {
        to_kshm_setting.scaled_width = scaled_width;
        to_kshm_setting.scaled_height = scaled_height;
    }
    to_kshm_setting.snapshot_enable = snapshot_enable;
    printf("to_kshm_setting rotate_enable:%d scale_enable:%d rotate_mode=%d scale_mode=%d snapshot_enable = %d\n" ,
           rotate_enable , scale_enable , rotate_mode , scale_mode , snapshot_enable);
    return 0;
}

static int hudi_vindvp_start(int argc , char *argv[])
{
    int opt;
    opterr = 0;
    optind = 0;
    int value = 0;
    struct vindvp_to_display_info dis_info = { DIS_TYPE_HD,DIS_LAYER_MAIN };

    if(vin_dvp_started == true)
    {
        return 0;
    }

    vpath = VINDVP_VIDEO_TO_DE;
    rotate_mode = ROTATE_TYPE_0;
    combine_mode = VINDVP_COMBINED_MODE_DISABLE;
    bg_color = VINDVP_BG_COLOR_BLACK;
    stop_mode = VINDVP_BLACK_SRCREEN_ANYWAY;

    if(!g_vin_hdl) {
        hudi_vin_dvp_open(&g_vin_hdl);
    }

    while((opt = getopt(argc , argv , "v:r:t:c:b:s:p:m:i:d:l:z:")) != EOF)
    {
        switch(opt)
        {
            case 'v':
                vpath = atoi(optarg);
                break;
            case 'r':
                rotate_mode = atoi(optarg);
                break;
            case 'm':
                mirror_mode = atoi(optarg);
                break;
            case 't':
                value = atoi(optarg);
                break;
            case 'c':
                combine_mode = atoi(optarg);
                break;
            case 'b':
                bg_color = atoi(optarg);
                break;
            case 's':
                stop_mode = atoi(optarg);
                break;
            case 'p':
                port = atoi(optarg);
                break;
            case 'i':
                dev_index = atoi(optarg);
                break;
            case 'd':
                if (atoi(optarg) == 0) {
                    vindvp_dis_type = DIS_TYPE_HD;
                } else {
                    vindvp_dis_type = DIS_TYPE_UHD;
                }
                break;
            case 'l':
                if (atoi(optarg) == 0)
                {
                    vindvp_dis_layer = DIS_LAYER_MAIN;
                }
                else
                {
                    vindvp_dis_layer = DIS_LAYER_AUXP;
                }
                break;
            case 'z':
                g_pbp_mode = atoi(optarg);
				break;
            default:
                break;
        }
    }

    dis_info.dis_type =  vindvp_dis_type;
    dis_info.dis_layer = vindvp_dis_layer;
    printf("vpath %d\n" , vpath);
    printf("combine_mode %d g_pbp_mode=%d dis_layer=%d\n" , combine_mode, g_pbp_mode, dis_info.dis_layer);
    hudi_vin_dvp_video_data_path_set(g_vin_hdl,vpath);
    hudi_vin_dvp_set_combine_mode(g_vin_hdl,combine_mode);
    hudi_vin_dvp_set_bg_color(g_vin_hdl,bg_color);
    hudi_vin_dvp_set_video_stop_mode(g_vin_hdl,stop_mode);
    hudi_vin_dvp_set_ext_dev(g_vin_hdl,dev_index);
    hudi_vin_dvp_set_ext_dev_input_port_num(g_vin_hdl,port);
    hudi_vin_dvp_set_display_info(g_vin_hdl,&dis_info);
    hudi_vin_dvp_set_pbp_mode(g_vin_hdl,g_pbp_mode);
    if (g_preview == true)
    {
        hudi_vin_dvp_set_display_rect(g_vin_hdl,&g_dis_rect);
    }

    if(vpath == VINDVP_VIDEO_TO_KSHM ||
       vpath == VINDVP_VIDEO_TO_DE_AND_KSHM ||
       vpath == VINDVP_VIDEO_TO_DE_ROTATE_AND_KSHM )
    {
        int ret;
        struct kshm_info kshm_hdl;

        hudi_vin_dvp_set_kshm(g_vin_hdl,to_kshm_setting);
        hudi_vin_dvp_get_kshm_access(g_vin_hdl,&video_read_hdl);

        init_completion(&video_read_task_completion);
        video_stop_read = 0;
        ret = xTaskCreate(vin_dvp_video_read_thread , "video_read_thread" ,
                          0x1000 , &video_read_hdl , portPRI_TASK_HIGH , NULL);
        if(ret != pdTRUE)
        {
            printf("kshm recv thread create failed\n");
        }
        creat_read_task = true;
    }

    if(vpath == VINDVP_VIDEO_TO_DE_ROTATE ||
       vpath == VINDVP_VIDEO_TO_DE_ROTATE_AND_KSHM)
    {
        printf("rotate_mode = 0x%x\n" , rotate_mode);
        hudi_vin_dvp_rotate_mode_set(g_vin_hdl, rotate_mode);
        printf("mirror_mode = 0x%x\n" , mirror_mode);
        hudi_vin_dvp_set_mirror_mode(g_vin_hdl,mirror_mode);
    }

    hudi_vin_dvp_start(g_vin_hdl);
    printf("vin dvp start ok\n");
    vin_dvp_started = true;
    return 0;
}

static int hudi_vindvp_stop(int argc , char *argv[])
{
    int opt;
    if(g_vin_hdl)
    {
        video_stop_read = 1;
        vin_dvp_started = false;

        if(vpath == VINDVP_VIDEO_TO_KSHM ||
           vpath == VINDVP_VIDEO_TO_DE_AND_KSHM ||
           vpath == VINDVP_VIDEO_TO_DE_ROTATE_AND_KSHM)
        {
            wait_for_completion_timeout(&video_read_task_completion , 3000);
        }

        hudi_vin_dvp_stop(g_vin_hdl);
        hudi_vin_dvp_close(g_vin_hdl);
        g_vin_hdl = NULL;
        return 0;
    }
    else
    {
        return -1;
    }
}

static int vindvp_enter(int argc , char *argv[])
{
    return 0;
}


static int hudi_vindvp_enable(int argc , char *argv[])
{
    if(g_vin_hdl)
    {
        hudi_vin_dvp_enable(g_vin_hdl);
    }
    return 0;
}

static int hudi_vindvp_disable(int argc , char *argv[])
{
    if(g_vin_hdl)
    {
        hudi_vin_dvp_disable(g_vin_hdl);
    }
    return 0;
}


static int hudi_vindvp_set_combine_regin_status(int argc , char *argv[])
{
    int opt;
    opterr = 0;
    optind = 0;
 
    combine_region_freeze_cfg_t region_cfg = {0};
 
    while((opt = getopt(argc , argv , "i:s:")) != EOF)
    {
        switch(opt)
        {
            case 'i':
                region_cfg.region = atoi(optarg);
                break;
            case 's':
                region_cfg.status = atoi(optarg);
                break;
            default:
                break;
        }
    }

    if(g_vin_hdl)
    {
        hudi_vin_dvp_combine_region_freeze(g_vin_hdl, &region_cfg);
    }

    return 0;
}

static int hudi_vindvp_capture_pictrue(int argc , char *argv[])
{
    int opt;
    opterr = 0;
    optind = 0;

    vindvp_combined_capture_mode_e capture_mode = VINDVP_COMBINED_CAPTRUE_ORIGINAL;

    while((opt = getopt(argc , argv , "m:")) != EOF)
    {
        switch(opt)
        {
            case 'm':
                capture_mode = (vindvp_combined_capture_mode_e)atoi(optarg);
                break;
           
            default:
                break;
        }
    }

    if(g_vin_hdl)
    {
        hudi_vin_dvp_capture_one_picture(g_vin_hdl, capture_mode);

        int ret;
        struct kshm_info kshm_hdl;

        if(false == creat_read_task)
        {
            hudi_vin_dvp_get_kshm_access(g_vin_hdl, &video_read_hdl);

            init_completion(&video_read_task_completion);
            video_stop_read = 0;
            ret = xTaskCreate(vin_dvp_video_read_thread , "video_read_thread" ,
                              0x1000 , &video_read_hdl , portPRI_TASK_HIGH , NULL);
            if(ret != pdTRUE)
            {
                printf("kshm recv thread create failed\n");
            }
            creat_read_task = true;
        }
        
    }
    return 0;
}

static int hudi_vindvp_get_video_info(int argc , char *argv[])
{
    int opt;
    struct vindvp_video_info video_info = { 0 };

    opterr = 0;
    optind = 0;

    if(g_vin_hdl)
    {
        hudi_vin_dvp_get_video_info(g_vin_hdl,&video_info);
        printf("w:%d h:%d fps:%d\n", video_info.width, video_info.height, video_info.frame_rate);
    }

    return 0;

}

static int hudi_vindvp_get_video_buf(int argc , char *argv[])
{
    int buf_size = 0;
    void *buf = NULL;
    int opt;
    opterr = 0;
    optind = 0;
    bool capture_y_only = false;
    int rotate_mode = 0;
    int isp_enable = 0;

    while ((opt = getopt(argc , argv , "y:r:i:")) != EOF)
    {
        switch (opt)
        {
            case 'y':
                capture_y_only = atoi(optarg);
                break;
            case 'r':
                rotate_mode = atoi(optarg);
                break;
            case 'i':
                isp_enable = atoi(optarg);
                printf("i=%d\n",isp_enable);
                break;
            default:
                break;
        }
    }
    if (g_vin_hdl)
    {
        struct vindvp_video_info video_info = { 0 };
        hudi_vin_dvp_get_video_info(g_vin_hdl,&video_info);
        hudi_vin_dvp_set_yuv_buf_capture_format(g_vin_hdl,capture_y_only);
        hudi_vin_dvp_set_yuv_buf_capture_rotate_mode(g_vin_hdl,rotate_mode);
        hudi_vin_dvp_set_swisp_enable(g_vin_hdl,isp_enable);
        printf("w:%d h:%d fps:%d\n" , video_info.width , video_info.height , video_info.frame_rate);

        buf_size = video_info.width * video_info.height * 4;
        hudi_vin_dvp_mmap(g_vin_hdl,&buf);
        printf("buf = 0x%x\n" , (int)buf);

        return 0;
    }
    else
    {
        return -1;
    }
}

static int hudi_vindvp_set_preview(int argc , char *argv[])
{
    (void)argc;
    (void)argv;
    if (atoi(argv[1]) < 0 || atoi(argv[1]) > 1920 ||
        atoi(argv[2]) < 0 || atoi(argv[2]) > 1080 ||
        atoi(argv[3]) <= 0 || atoi(argv[3]) + atoi(argv[1]) > 1920 ||
        atoi(argv[4]) <= 0 || atoi(argv[4]) + atoi(argv[2]) > 1080 ||
        atoi(argv[5]) < 0 || atoi(argv[5]) > 1920 ||
        atoi(argv[6]) < 0 || atoi(argv[6]) > 1080 ||
        atoi(argv[7]) <= 0 || atoi(argv[7]) + atoi(argv[5]) > 1920 ||
        atoi(argv[8]) <= 0 || atoi(argv[8]) + atoi(argv[6]) > 1080)
    {
        printf("invalid args\n");
        printf("0 <= x <= 1920, 0 <= y <= 1080, 0 < x + w <= 1920, 0 < y + h <= 1080\n");
        return -1;
    }
    g_dis_rect.src_rect.x = atoi(argv[1]);
    g_dis_rect.src_rect.y = atoi(argv[2]);
    g_dis_rect.src_rect.w = atoi(argv[3]);
    g_dis_rect.src_rect.h = atoi(argv[4]);
    g_dis_rect.dst_rect.x = atoi(argv[5]);
    g_dis_rect.dst_rect.y = atoi(argv[6]);
    g_dis_rect.dst_rect.w = atoi(argv[7]);
    g_dis_rect.dst_rect.h = atoi(argv[8]);
    g_preview = true;
    if (g_vin_hdl)
    {
        hudi_vin_dvp_set_display_rect(g_vin_hdl,&g_dis_rect);
    }
    return 0;
}
static int vindvp_dump(int argc , char *argv[])
{
    int opt;
    opterr = 0;
    optind = 0;
    long buf_addr = 0;
    int len = 0;
    FILE *fd = 0;
    long long tmp = 0;
    char m_video_file_name[256] = { 0 };
    int index = 0;

    while ((opt = getopt(argc , argv , "b:s:i:")) != EOF)
    {
        switch (opt)
        {
            case 'b':
                tmp = strtoll(optarg , NULL , 16);
                buf_addr = (unsigned long)tmp;
                break;
            case 's':
                len = atoi(optarg);
                break;
            case 'i':
                index = atoi(optarg);
                break;
            default:
                break;
        }
    }
    sprintf(m_video_file_name , "/media/sda1/vindvp%d.bin" , index);
    fd = fopen(m_video_file_name , "w");
    //len = 8355840;
    printf("buf_addr = 0x%lx len = %d\n" , buf_addr , len);
    fwrite((char *)buf_addr , 1 , len , fd);
    fsync((int)fd);
    fclose(fd);

    return 0;
}

static int hudi_vindvp_set_color(int argc , char *argv[])
{
    int opt;
    dvp_enhance_t dvp_device_color;
    if(!g_vin_hdl)
    {
        printf("xxx\n");
        return -1;
    }

    while ((opt = getopt(argc , argv , "t:d:")) != EOF)
    {
        switch (opt)
        {
            case 't':
                dvp_device_color.type = atoi(optarg);
                break;
            case 'd':
                dvp_device_color.value = atoi(optarg);
                break;
            default:
                break;
        }
    }  

    hudi_vin_dvp_set_enhance(g_vin_hdl , &dvp_device_color);
    
    return 0;
}

CONSOLE_CMD(vin_dvp , NULL , vindvp_enter , CONSOLE_CMD_MODE_SELF , "enter vin dvp or ahd")
CONSOLE_CMD(start , "vin_dvp" , hudi_vindvp_start , CONSOLE_CMD_MODE_SELF , "-v path -z pbp mode 0:disable 1:enable -l layer 0:mp 1:auxp")
CONSOLE_CMD(stop , "vin_dvp" , hudi_vindvp_stop , CONSOLE_CMD_MODE_SELF , "vin_dvp_stop")
CONSOLE_CMD(enable , "vin_dvp" , hudi_vindvp_enable , CONSOLE_CMD_MODE_SELF , "vin_dvp_enable")
CONSOLE_CMD(disable , "vin_dvp" , hudi_vindvp_disable , CONSOLE_CMD_MODE_SELF , "vin_dvp_disable")
CONSOLE_CMD(set_region , "vin_dvp" , hudi_vindvp_set_combine_regin_status , CONSOLE_CMD_MODE_SELF , "vin_set_set_region")
CONSOLE_CMD(capture , "vin_dvp" , hudi_vindvp_capture_pictrue , CONSOLE_CMD_MODE_SELF , "vin_dvp_capture_pictrue")
CONSOLE_CMD(get_video_info , "vin_dvp" , hudi_vindvp_get_video_info , CONSOLE_CMD_MODE_SELF , "get_video_info")
CONSOLE_CMD(get_video_buf , "vin_dvp" , hudi_vindvp_get_video_buf , CONSOLE_CMD_MODE_SELF , "get vin dvp video buf")
CONSOLE_CMD(dump , "vin_dvp" , vindvp_dump , CONSOLE_CMD_MODE_SELF , "dump data")
CONSOLE_CMD(set_kshm , "vin_dvp" , hudi_vin_dvp_set_to_kshm_setting , CONSOLE_CMD_MODE_SELF , "set_kshm(r:rotate mode s: scale enable w:scaled width h:scaled height v: 0:video mode 1:still pictrue mode)")
CONSOLE_CMD(preview , "vin_dvp" , hudi_vindvp_set_preview , CONSOLE_CMD_MODE_SELF , "preview src dst, base on 1920*1080\n\t\t\t""for example: preview 0 0 1920 1080  800 450 320 180")
CONSOLE_CMD(color , "vin_dvp" , hudi_vindvp_set_color , CONSOLE_CMD_MODE_SELF , "adjust color")
