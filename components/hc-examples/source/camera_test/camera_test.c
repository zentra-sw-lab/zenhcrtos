
#ifdef __linux__
#include <signal.h>
#include "console.h"
#include <sys/msg.h>
#include <termios.h>
#include <poll.h>
#include <linux/fb.h>
#else
#include <kernel/lib/console.h>
#include <kernel/fb.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#endif

#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <hcuapi/dis.h>
#include <hcuapi/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <assert.h>
#include <pthread.h>
#include <ffplayer.h>
#include <hcuapi/codec_id.h>
#include <errno.h>
#include <hcuapi/common.h>
#include <sys/statfs.h>
#include "/usr/include/linux/videodev2.h"
#include "/usr/include/linux/v4l2-controls.h"

#define PICwidth   1280 //1280 //640 //1920
#define PICheight  720 //720 //480 //1080
#define VIDEOCOUNT  5
#define IDLE_WAIT_TIME    30000

struct videobuffer{
    void *start;
    size_t length;
    int     active_len;
    int     toshow_flag;          // 1 need show, 0 no new data
};

typedef struct uvc_decoder {
	struct video_config cfg;
	int fd;
}uvc_decoder;

static pthread_mutex_t ucvcam_recv_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t ucvcam_show_mutex = PTHREAD_MUTEX_INITIALIZER;
static uvc_decoder *usbcam_decoder = NULL;
static unsigned char UVC_dev_exist = 0;//uvc devive insert
static int      fd_video = -1;
static int cur_video_fps = 30;
static short Duse_index  = 0;
static struct videobuffer framebuf[VIDEOCOUNT]={0};
static unsigned char uvcreadD_start = 0;
static unsigned char uvcshow_start = 0;
static bool IsRecode=false;
static FILE* mjpg_file=NULL;
static int StopVideoRecording(int argc , char *argv[]);

void set_aspect_mode(dis_tv_mode_e ratio , dis_mode_e dis_mode)
{
    int fd = open("/dev/dis" , O_RDWR);
    printf("ratio: %d, dis_mode: %d, fd: %d" , ratio , dis_mode , fd);
    if( fd < 0 )
        return;
    dis_aspect_mode_t aspect = { 0 };
    aspect.distype = DIS_TYPE_HD;
    aspect.tv_mode = ratio;
    aspect.dis_mode = dis_mode;
    ioctl(fd , DIS_SET_ASPECT_MODE , &aspect);
    close(fd);
}

static uvc_decoder *h264_decode_init(int width , int height , uint8_t *extradata , int size)
{
    uvc_decoder *p = malloc(sizeof(uvc_decoder));
    memset(&p->cfg, 0, sizeof(struct video_config));

    set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX);

    p->cfg.codec_id = HC_AVCODEC_ID_MJPEG;
    p->cfg.sync_mode = 0;
    p->cfg.quick_mode = 0;//quick_mode_enable;
    p->cfg.decode_mode = VDEC_WORK_MODE_KSHM;

    p->cfg.pic_width = width;
    p->cfg.pic_height = height;
    p->cfg.frame_rate = 60 * 1000;

    printf("h264_decode_init: width=%d, height=%d, frame_rate=%d\n" , width, height,p->cfg.frame_rate);

    p->cfg.pixel_aspect_x = 1;
    p->cfg.pixel_aspect_y = 1;
    p->cfg.preview = 0;
    p->cfg.extradata_size = size;
    p->cfg.codec_tag = 0x6765706a;//"jpeg"

    p->cfg.rotate_enable = 0;
    memcpy(p->cfg.extra_data, extradata, size);
    p->fd = open("/dev/viddec", O_RDWR);
    if (p->fd < 0) {
        free(p);
        printf("Open /dev/viddec error.");
        return NULL;
    }

    if (ioctl(p->fd, VIDDEC_INIT, &(p->cfg)) != 0) {
        printf("Init viddec error.");
        close(p->fd);
        free(p);
        return NULL;
    }

    ioctl(p->fd, VIDDEC_START, 0);

    return p;
}

static void init_video_config(void)
{
    uint8_t *extradata = NULL;
    int extradata_size = 0;

    if (!usbcam_decoder)
    {
        usbcam_decoder = h264_decode_init(1920 , 1080 , extradata , extradata_size);
        if (usbcam_decoder == NULL)
        {
            printf("decode init fail\n");
            return -1;
        }
    }
    printf("usbcam_decoder=0x%x init_decoder OK \n", __LINE__, usbcam_decoder);
}

static int openCamera(int id)
{
    char devicename[14];
    memset(devicename, 0, 14);
    sprintf(devicename,"/dev/video%d",id);
    fd_video = open(devicename, O_RDWR | O_NONBLOCK, 0);
    if(fd_video <0 ){
        printf("open video%d fail.\n", id);
        return -1;
    }
    printf("open video%d OK. fd_video=0x%x\n", id, fd_video);
    return 0;
}

static void capabilityCamera(void)
{
    struct v4l2_capability cap;
    if (ioctl(fd_video, VIDIOC_QUERYCAP, &cap) == -1)
    {
        printf("\t Error opening device: unable to query device.\n");
        return;
    }
    else
    {
        printf("capabilityCamera:\n");
        printf("\t driver:\t%s\n",cap.driver);
        printf("\t card:\t\t%s\n",cap.card);
        printf("\t bus_info:\t%s\n",cap.bus_info);
        printf("\t version:\t%d\n",cap.version);
        printf("\t capabilities:\t%x\n",cap.capabilities);
        if ((cap.capabilities & V4L2_CAP_VIDEO_CAPTURE) == V4L2_CAP_VIDEO_CAPTURE)
        {
            printf("\t Device: supports capture.\n");
        }

        if ((cap.capabilities & V4L2_CAP_STREAMING) == V4L2_CAP_STREAMING)
        {
            printf("\t Device: supports streaming.\n");
        }
    }
}

static void enumfmtCamera(void)
{
    int ret;
    v4l2_std_id std_id;
    static struct v4l2_fmtdesc fmtdesc;//video format

    do{
        ret = ioctl(fd_video, VIDIOC_QUERYSTD,&std_id);
    }while (ret == -1 && errno == EAGAIN);

    switch(std_id){
        case V4L2_STD_NTSC:
            printf("std_id NTSC format:\n");
            break;
        case V4L2_STD_PAL:
            printf("std_id PAL format:\n");
            break;
        default:
            printf("std_id no define format=0x%x\n", std_id);
            break;
    }

    memset(&fmtdesc, 0, sizeof(fmtdesc));
    fmtdesc.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    printf("fmtdesc.type=%d\n", fmtdesc.type);

    while((ioctl(fd_video, VIDIOC_ENUM_FMT, &fmtdesc)) != -1)
    {
        printf("index:%d   \n\tpixelformat:%c%c%c%c  \n\tdescription:%s\n",fmtdesc.index, fmtdesc.pixelformat&0xff,
            (fmtdesc.pixelformat>>8)&0xff,(fmtdesc.pixelformat>>16)&0xff,
            (fmtdesc.pixelformat>>24)&0xff,fmtdesc.description);
        fmtdesc.index++;
    }
}

static int setfmtCamera(void)
{
    int ret;
    struct v4l2_format format;

    format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    format.fmt.pix.width = PICwidth;
    format.fmt.pix.height = PICheight;
    format.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;//V4L2_PIX_FMT_YUYV;  // ???yuyv????
    format.fmt.pix.field = V4L2_FIELD_INTERLACED;
    ret = ioctl(fd_video, VIDIOC_S_FMT, &format);
    if(ret < 0){
        printf("ret=0x%x VIDIOC_S_FMT fail\n", ret);
        return -1;
    }
    memset(&format, 0, sizeof(format));
    format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ret = ioctl(fd_video, VIDIOC_G_FMT, &format);
    if(ret < 0)
    {
        printf("ret=0x%x VIDIOC_G_FMT fail\n", ret);
        return -1;
    }
    else
    {
        printf("setfmtCamera: \n");
        printf("\t fmt.type: \t %d\n",format.type);
        printf("\t pix.pixelformat:%c%c%c%c\n", 
            format.fmt.pix.pixelformat & 0xFF,
            (format.fmt.pix.pixelformat >> 8) & 0xFF,
            (format.fmt.pix.pixelformat >> 16) & 0xFF, 
            (format.fmt.pix.pixelformat >> 24) & 0xFF);
        printf("\t pix.width: \t %d\n",format.fmt.pix.width);
        printf("\t pix.height:\t %d\n",format.fmt.pix.height);
        printf("\t pix.field:\t %d\n",format.fmt.pix.field);
    }
    return 0;
}

static int setvideofps(void)
{
    int ret;
    struct v4l2_streamparm setfps;
    memset(&setfps, 0, sizeof(struct v4l2_streamparm));
    setfps.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    setfps.parm.capture.timeperframe.numerator = 1;
    setfps.parm.capture.timeperframe.denominator = 30;

    ret = ioctl(fd_video, VIDIOC_S_PARM, &setfps);
    if (ret == -1){
        printf("init VIDIOC_S_PARM fail\n");
    }
    printf("denominator: %d \n",setfps.parm.capture.timeperframe.denominator);

    ret = ioctl(fd_video, VIDIOC_G_PARM, &setfps);
    if (ioctl(fd_video, VIDIOC_G_PARM, &setfps) == -1){
        printf("init VIDIOC_G_PARM fail\n");
    }

    cur_video_fps = setfps.parm.capture.timeperframe.denominator;
    printf("Set uvc frame bps: %d / %d, type=%d\n", setfps.parm.capture.timeperframe.denominator,setfps.parm.capture.timeperframe.numerator, setfps.type );
    return 0;
}

static int initmmap(void)
{
    struct v4l2_requestbuffers reqbuf;
    struct v4l2_buffer buf;
    int i, ret;

    reqbuf.count = VIDEOCOUNT;
    reqbuf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    reqbuf.memory = V4L2_MEMORY_MMAP;
    ret = ioctl(fd_video, VIDIOC_REQBUFS, &reqbuf);
    if(-1 == ret){
        printf("ret=0x%x VIDIOC_REQBUFS fail\n", ret);
        return -1;
    }

    for(i =0; i < reqbuf.count; i++){
        memset(&buf, 0, sizeof(buf));
        buf.index = i;
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;//?? need or not
        buf.memory = V4L2_MEMORY_MMAP;
        ret = ioctl(fd_video, VIDIOC_QUERYBUF, &buf);
        if (-1 == ret)
        {
            printf("ret=0x%x VIDIOC_QUERYBUF fail\n", ret);
            return -1;
        }
        pthread_mutex_lock(&ucvcam_recv_mutex);

        Duse_index = 0;
        framebuf[i].toshow_flag = 0;
        framebuf[i].active_len = 0;
        framebuf[i].length = buf.length;
        framebuf[i].start = mmap(NULL, buf.length, PROT_READ|PROT_WRITE, MAP_SHARED, fd_video, buf.m.offset);
        if(framebuf[i].start == MAP_FAILED){
            pthread_mutex_unlock(&ucvcam_recv_mutex);
            printf(" buffer map error\n");
            return -1;
        }
        else{
            memset(framebuf[i].start, 0, framebuf[i].length);
            ret = ioctl(fd_video, VIDIOC_QBUF, &buf);
            if (ret < 0){
                printf("ret=0x%x VIDIOC_QBUF fail\n", ret);
                return -1;
            }
            pthread_mutex_unlock(&ucvcam_recv_mutex);
            
        }
        printf("start:%p  length:%d\n",framebuf[i].start, framebuf[i].length);
    }
    return 0;
}

static int startcap(void)
{
    int ret = -1, i = 0;
    struct v4l2_buffer buf;
    enum v4l2_buf_type type;

    type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ret = ioctl(fd_video, VIDIOC_STREAMON, &type);
    if(0 != ret){
        printf("ret=0x%x VIDIOC_STREAMON fail\n", ret);
    }
    return 0;
}

static int usbcam_cfg_init(void)
{
    int ret;
    ret = openCamera(0);
    if (0 == ret){
        UVC_dev_exist = 1;
        capabilityCamera();
        enumfmtCamera();   
        setfmtCamera();    
        setvideofps();    
        initmmap();      
        startcap();       
    }
    else{
        UVC_dev_exist = 0;
    }
    return 0;
}

static void closeCamera(void)
{
    int ret=-1, i;
    enum v4l2_buf_type type;

    if (fd_video == -1){
        printf("/dev/video had close\n");
        return;
    }
    type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ret = ioctl(fd_video,VIDIOC_STREAMOFF, &type);
    if(0 != ret){   
        printf("VIDIOC_STREAMOFF fail\n");
    }
        
    if (fd_video >= 0){
        printf("/dev/video target is closed fd_video=%d\n",fd_video);
        close(fd_video);
        fd_video = -1;
    }

    pthread_mutex_lock(&ucvcam_recv_mutex);
    for(i = 0; i < VIDEOCOUNT; i++){
        if (framebuf[i].start){
            framebuf[i].toshow_flag = 0;
            framebuf[i].active_len = 0;
            munmap(framebuf[i].start, framebuf[i].length);
            framebuf[i].start = NULL;
        }
    }
    pthread_mutex_unlock(&ucvcam_recv_mutex);
}

static int h264_decode(uvc_decoder *p , uint8_t *video_frame , int packet_size)
{
    int write_len, err_count;
    AvPktHd pkthd = { 0 };

    if (!p){
        printf("UVC2: p is NULL\n");
        return 0;
    }
    pkthd.pts = -1;
    pkthd.dur = 0;
    pkthd.size = packet_size;
    pkthd.flag = AV_PACKET_ES_DATA;
    pkthd.video_rotate_mode = 0;

    if( write(p->fd , (uint8_t *)&pkthd , sizeof(AvPktHd)) != sizeof(AvPktHd) ) {
        printf("UVC2: Write AvPktHd fail\n");
        return -1;
    }

    write_len = write(p->fd , video_frame , packet_size);
    if( write_len == packet_size )
        return 0;

    err_count = 0;
    while( write_len != packet_size && err_count < 10) {
        usleep(2000);
        write_len = write(p->fd , video_frame , packet_size);
        if( write_len != packet_size )
            printf("Loop:Writevideo_frame fail %d != %d\n", write_len, packet_size);
        err_count ++;
    }
    if( write_len != packet_size ) {
        printf("UVC2: Write video_frame error fail %d != %d\n", write_len, packet_size);
        ioctl(p->fd , VIDDEC_FLUSH , 0);
        return -2;
    }
    return 0;
}

static void h264_decoder_destroy(uvc_decoder *p)
{
    if( !p )
        return;

    if( p->fd > 0 ) {
        close(p->fd);
    }
    free(p);
    return;
}

static void deinit_video_config(void)
{
    if (usbcam_decoder)
    {
        h264_decoder_destroy(usbcam_decoder);
        usbcam_decoder = NULL;
    }
    printf("deinit_decoder end\n");
}

static void *showfram_task(void *arg)
{
    int ret;
    char decord_err_count = 0;
    unsigned char *newbuf;

    while (uvcshow_start)
    {
        if (framebuf[Duse_index].toshow_flag){
            if(IsRecode){
                fwrite(framebuf[Duse_index].start, framebuf[Duse_index].active_len, 1,mjpg_file);
            }

            if (h264_decode(usbcam_decoder, framebuf[Duse_index].start, framebuf[Duse_index].active_len))
            {
                framebuf[Duse_index].toshow_flag = 0;
                decord_err_count++;
                if (decord_err_count > 5){
                    decord_err_count = 0;
                    printf("closeCamera reset!! %s %d \n",__func__,__LINE__);
                    closeCamera();
                    UVC_dev_exist = 0;
                    usleep(IDLE_WAIT_TIME);
                    deinit_video_config();
                    init_video_config();
                }
            }
            else{
                framebuf[Duse_index].toshow_flag = 0;
                if (decord_err_count){
                    decord_err_count = 0;
                }
            }
        }
        usleep(IDLE_WAIT_TIME);
    }
}

static void *readfram_task(void *arg)
{
    struct pollfd pollfd;
    int ret;
    struct v4l2_buffer buf;
    static short timeout_count = 0;

    while (uvcreadD_start)
    {
        if (!UVC_dev_exist){
            usbcam_cfg_init();
            if (!UVC_dev_exist){
                usleep(1000*1000);
            }
            usleep(IDLE_WAIT_TIME);
            continue;
        }

        pollfd.fd = fd_video;
        pollfd.events = POLLIN;
        pollfd.revents = 0;
        ret = poll(&pollfd, 1, 1800);
        if(ret > 0){
            if(pollfd.revents & POLLIN){
                memset(&buf, 0, sizeof(buf));
                buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
                buf.memory = V4L2_MEMORY_MMAP;
                ret = ioctl(fd_video, VIDIOC_DQBUF, &buf);
                if(0 != ret){
                    printf("ret=0x%x VIDIOC_DQBUF fail.\n", ret);
                    continue;
                }

                pthread_mutex_lock(&ucvcam_recv_mutex);
                framebuf[buf.index].active_len= buf.bytesused;
                Duse_index = buf.index;
                framebuf[buf.index].toshow_flag = 1;
                pthread_mutex_unlock(&ucvcam_recv_mutex);
                usleep(15000);

                #if 0
                {
                    if(buf.bytesused >= 80 * 1024)
                        printf(" ==> %d:%d\n", buf.index, buf.bytesused);
                }
                #endif

                ret = ioctl(fd_video, VIDIOC_QBUF, &buf);
                if(0 != ret)
                    printf("ret=0x%x VIDIOC_QBUF fail. \n", ret);
                continue;
            }
            else{
                printf("-poll revents=0x%x- Err \n", pollfd.revents);
                if (uvcreadD_start){
                    closeCamera();
                }
                    

                UVC_dev_exist = 0;
                printf("-poll revents=0x%x- Err End\n", pollfd.revents);
            }
        }
        else{
            printf("poll revents=0x%x- Err End is fail %s %d\n",pollfd.revents,__func__,__LINE__);
            timeout_count++;
            if (timeout_count > 5)
            {
                if (uvcreadD_start){
                    closeCamera();

                    usleep(IDLE_WAIT_TIME);
                    usbcam_cfg_init();
                }
                timeout_count = 0;
            }
        }
        usleep(IDLE_WAIT_TIME);
    }
}

static void osd_onoff(bool is_on)
{
    int fd;
    fd = open("/dev/fb0", O_RDWR);
    if(fd < 0) {
        printf("Cannot open /dev/fb0\n");
        return;
    }

    if(is_on == true) {
        if (ioctl(fd, FBIOBLANK, FB_BLANK_UNBLANK) != 0) {
            printf("fb0 ioctrl FBIOBLANK error\n");
            goto __osd_exit;
        }
    } else {
        if (ioctl(fd, FBIOBLANK, FB_BLANK_NORMAL) != 0) {
            printf("fb0 ioctrl FBIOBLANK error\n");
            goto __osd_exit;
        }
    }
__osd_exit:
    close(fd);
    return;
}

static int CameraStart(int argc , char *argv[])
{   
    osd_onoff(false);
    pthread_attr_t attr;
    pthread_t uvcshow_thd_id, uvcread_thd_id;
    int ret = -1;
    uvcshow_start = 1;
    uvcreadD_start = 1;

    pthread_mutex_init(&ucvcam_show_mutex, NULL);
    pthread_mutex_init(&ucvcam_recv_mutex, NULL);

    init_video_config();
    usbcam_cfg_init();

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x3000);
    pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED);
    if(pthread_create(&uvcshow_thd_id, &attr, showfram_task, NULL)) {
        printf("showfram_task is fail %s %d\n",__func__,__LINE__);
        return -1;
    }

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED);
    if(pthread_create(&uvcread_thd_id, &attr, readfram_task, NULL)) {
        printf("readfram_task is fail %s %d\n",__func__,__LINE__);
        return -1;
    }
    return 0;
}

static int CameraStop(int argc , char *argv[])
{
    if(IsRecode){
        StopVideoRecording(0,NULL);
    }

    osd_onoff(true);
    uvcshow_start=0;
    uvcreadD_start=0;
    Duse_index=0;
    closeCamera();
    pthread_mutex_destroy(&ucvcam_show_mutex);
    pthread_mutex_destroy(&ucvcam_recv_mutex);
    return 0;
}

static int GetBrightness(int argc , char *argv[])
{
    struct v4l2_queryctrl queryctrl;
    memset(&queryctrl, 0, sizeof(queryctrl));
    queryctrl.id = V4L2_CID_BRIGHTNESS;
    if (ioctl(fd_video, VIDIOC_QUERYCTRL, &queryctrl) == -1) {
        perror("GetBrightness VIDIOC_QUERYCTRL fail");
        return -1;
    }
    printf("Brightness min:%d\n", queryctrl.minimum);
    printf("Brightness max:%d\n", queryctrl.maximum);

    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_BRIGHTNESS;
    if (ioctl(fd_video, VIDIOC_G_CTRL, &control) == -1) {
        perror("GetBrightness VIDIOC_G_CTRL fail");
        return -1;
    }
    printf("Brightness val:%d\n", control.value);
    return 0;
}
static int SetBrightness(int argc , char *argv[])
{
    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_BRIGHTNESS;
    control.value = atoi(argv[1]);  
    if (ioctl(fd_video, VIDIOC_S_CTRL, &control) == -1) {
        perror("SetBrightness VIDIOC_S_CTRL fail");
        return -1;
    }
    return 0;
}

static int GetContrast(int argc , char *argv[])
{
    struct v4l2_queryctrl queryctrl;
    memset(&queryctrl, 0, sizeof(queryctrl));
    queryctrl.id = V4L2_CID_CONTRAST;
    if (ioctl(fd_video, VIDIOC_QUERYCTRL, &queryctrl) == -1) {
        perror("GetContrast VIDIOC_QUERYCTRL fail");
        return -1;
    }
    printf("GetContrast min:%d\n", queryctrl.minimum);
    printf("GetContrast max:%d\n", queryctrl.maximum);

    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_CONTRAST;
    if (ioctl(fd_video, VIDIOC_G_CTRL, &control) == -1) {
        perror("GetContrast VIDIOC_G_CTRL fail");
        return -1;
    }
    printf("GetContrast val:%d\n", control.value);
    return 0;
}
static int SetContrast(int argc , char *argv[])
{
    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_CONTRAST;
    control.value = atoi(argv[1]);
    if (ioctl(fd_video, VIDIOC_S_CTRL, &control) == -1) {
        perror("SetContrast VIDIOC_S_CTRL fail");
        return -1;
    }
}

static int GetSaturation(int argc , char *argv[])
{
    struct v4l2_queryctrl queryctrl;
    memset(&queryctrl, 0, sizeof(queryctrl));
    queryctrl.id = V4L2_CID_SATURATION;
    if (ioctl(fd_video, VIDIOC_QUERYCTRL, &queryctrl) == -1) {
        perror("GetSaturation VIDIOC_QUERYCTRL fail");
        return -1;
    }
    printf("GetSaturation min:%d\n", queryctrl.minimum);
    printf("GetSaturation max:%d\n", queryctrl.maximum);

    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_SATURATION;
    if (ioctl(fd_video, VIDIOC_G_CTRL, &control) == -1) {
        perror("GetSaturation VIDIOC_G_CTRL fail");
        return -1;
    }
    printf("GetSaturation val:%d\n", control.value);
    return 0;
}
static int SetSaturation(int argc , char *argv[])
{
    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_SATURATION;
    control.value = atoi(argv[1]);
    if (ioctl(fd_video, VIDIOC_S_CTRL, &control) == -1) {
        perror("SetSaturation VIDIOC_S_CTRL fail");
        return -1;
    }
}


//曝光度
static int GetExposureAuto(int argc , char *argv[])
{
    struct v4l2_queryctrl queryctrl;
    memset(&queryctrl, 0, sizeof(queryctrl));
    queryctrl.id = V4L2_CID_EXPOSURE_AUTO;
    if (ioctl(fd_video, VIDIOC_QUERYCTRL, &queryctrl) == -1) {
        perror("GetExposureAuto VIDIOC_QUERYCTRL fail");
        return -1;
    }
    printf("GetExposureAuto min:%d\n", queryctrl.minimum);
    printf("GetExposureAuto max:%d\n", queryctrl.maximum);

    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_EXPOSURE_AUTO;
    if (ioctl(fd_video, VIDIOC_G_CTRL, &control) == -1) {
        perror("GetExposureAuto VIDIOC_G_CTRL fail");
        return -1;
    }
    printf("GetExposureAuto val:%d\n", control.value);
    return 0;
}

static int SetExposureAuto(int argc , char *argv[])
{
    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_EXPOSURE_AUTO;
    control.value = atoi(argv[1]);
    if (ioctl(fd_video, VIDIOC_S_CTRL, &control) == -1) {
        perror("SetExposureAuto VIDIOC_S_CTRL fail");
        return -1;
    }
}

static int GetExposureAbs(int argc , char *argv[])
{
    struct v4l2_queryctrl queryctrl;
    memset(&queryctrl, 0, sizeof(queryctrl));
    queryctrl.id = V4L2_CID_EXPOSURE_ABSOLUTE;
    if (ioctl(fd_video, VIDIOC_QUERYCTRL, &queryctrl) == -1) {
        perror("GetExposureAbs VIDIOC_QUERYCTRL fail");
        return -1;
    }
    printf("GetExposureAbs min:%d\n", queryctrl.minimum);
    printf("GetExposureAbs max:%d\n", queryctrl.maximum);

    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_EXPOSURE_ABSOLUTE;
    if (ioctl(fd_video, VIDIOC_G_CTRL, &control) == -1) {
        perror("GetExposureAbs VIDIOC_G_CTRL fail");
        return -1;
    }
    printf("GetExposureAbs val:%d\n", control.value);
    return 0;
}

static int SetExposureAbs(int argc , char *argv[])
{
    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_EXPOSURE_ABSOLUTE;
    control.value = atoi(argv[1]);
    if (ioctl(fd_video, VIDIOC_S_CTRL, &control) == -1) {
        perror("SetExposureAbs VIDIOC_S_CTRL fail");
        return -1;
    }
}

//对焦
static int GetFocusAbs(int argc , char *argv[])
{
    struct v4l2_queryctrl queryctrl;
    memset(&queryctrl, 0, sizeof(queryctrl));
    queryctrl.id = V4L2_CID_FOCUS_ABSOLUTE;
    if (ioctl(fd_video, VIDIOC_QUERYCTRL, &queryctrl) == -1) {
        perror("GetFocusAbs VIDIOC_QUERYCTRL fail");
        return -1;
    }
    printf("GetFocusAbs min:%d\n", queryctrl.minimum);
    printf("GetFocusAbs max:%d\n", queryctrl.maximum);

    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_FOCUS_ABSOLUTE;
    if (ioctl(fd_video, VIDIOC_G_CTRL, &control) == -1) {
        perror("GetFocusAbs VIDIOC_G_CTRL fail");
        return -1;
    }
    printf("GetFocusAbs val:%d\n", control.value);
    return 0;
}

static int SetFocusAbs(int argc , char *argv[])
{
    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_FOCUS_ABSOLUTE;
    control.value = atoi(argv[1]);
    if (ioctl(fd_video, VIDIOC_S_CTRL, &control) == -1) {
        perror("SetFocusAbs VIDIOC_S_CTRL fail");
        return -1;
    }
}

static int GetFocusAuto(int argc , char *argv[])
{
    struct v4l2_queryctrl queryctrl;
    memset(&queryctrl, 0, sizeof(queryctrl));
    queryctrl.id = V4L2_CID_FOCUS_AUTO;
    if (ioctl(fd_video, VIDIOC_QUERYCTRL, &queryctrl) == -1) {
        perror("GetFocusAuto VIDIOC_QUERYCTRL fail");
        return -1;
    }
    printf("GetFocusAuto min:%d\n", queryctrl.minimum);
    printf("GetFocusAuto max:%d\n", queryctrl.maximum);

    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_FOCUS_AUTO;
    if (ioctl(fd_video, VIDIOC_G_CTRL, &control) == -1) {
        perror("GetFocusAuto VIDIOC_G_CTRL fail");
        return -1;
    }
    printf("GetFocusAuto val:%d\n", control.value);
    return 0;
}

static int SetFocusAuto(int argc , char *argv[])
{
    struct v4l2_control control;
    memset(&control, 0, sizeof(control));
    control.id = V4L2_CID_FOCUS_AUTO;
    control.value = atoi(argv[1]);
    if (ioctl(fd_video, VIDIOC_S_CTRL, &control) == -1) {
        perror("SetFocusAuto VIDIOC_S_CTRL fail");
        return -1;
    }
}

static int CaptureOneFrame(int argc , char *argv[])
{
    if(argc !=2){
        printf("Enter: CaptureOneFrame /media/hdd/OneFrame.jpg \n");
        return -1;
    }

    FILE* jpg_file = fopen(argv[1], "wb");
    if (!jpg_file) {
        printf("Error opening jpg file for reading.\n");
        return -1;
    }

    if (framebuf[Duse_index].toshow_flag){
        fwrite(framebuf[Duse_index].start, framebuf[Duse_index].active_len, 1,jpg_file);
        printf("framebuf[Duse_index].active_len =%d\n",framebuf[Duse_index].active_len);
    }else{
        printf("CaptureOneFrame Try again\n");
        return -1;
    }

    fflush(jpg_file);

    if (jpg_file && fsync(fileno(jpg_file)) == -1) {
        perror("fsync");
    }

    fclose(jpg_file);

    printf("CaptureOneFrame Successful\n");
}

static int StartVideoRecording(int argc , char *argv[])
{
    if(argc !=2){
        printf("Enter: StartVideoRecording /media/hdd/video.mjpg \n");
        return -1;
    }

    if(!mjpg_file){
        mjpg_file = fopen(argv[1], "wb");
        if (!mjpg_file) {
            printf("Error opening Mjpg file for reading.\n");
            return -1;
        }
        IsRecode=true;

        printf("Start Recording\n");
    }
}

static int StopVideoRecording(int argc , char *argv[])
{
    if(argc >=2){
        printf("Enter: StopVideoRecording \n");
        return -1;
    }

    IsRecode=false;

    if(mjpg_file){
        fflush(mjpg_file);

        if (mjpg_file && fsync(fileno(mjpg_file)) == -1) {
            perror("fsync");
        }

        fclose(mjpg_file);
        mjpg_file=NULL;

        printf("Recording Successful\n");
    }
}

#ifdef __linux__
static struct termios stored_settings;
static void exit_console(int signo)
{
    (void)signo;
    tcsetattr(0 , TCSANOW , &stored_settings);
    exit(0);
}

int main (int argc, char *argv[])
{
    struct termios new_settings;

	tcgetattr(0, &stored_settings);
	new_settings = stored_settings;
	new_settings.c_lflag &= ~(ICANON | ECHO | ISIG);
	new_settings.c_cc[VTIME] = 0;
	new_settings.c_cc[VMIN] = 1;
	tcsetattr(0, TCSANOW, &new_settings);

	signal(SIGTERM, exit_console);
	signal(SIGINT, exit_console);
	signal(SIGSEGV, exit_console);
	signal(SIGBUS, exit_console);
    console_init("camera_test:");
    console_register_cmd(NULL, "start", CameraStart, CONSOLE_CMD_MODE_SELF, "CameraStart");
    console_register_cmd(NULL, "stop", CameraStop, CONSOLE_CMD_MODE_SELF, "CameraStop");
    console_register_cmd(NULL, "SetBrightness", SetBrightness, CONSOLE_CMD_MODE_SELF, "SetBrightness");
    console_register_cmd(NULL, "GetBrightness", GetBrightness, CONSOLE_CMD_MODE_SELF, "GetBrightness");
    console_register_cmd(NULL, "SetContrast", SetContrast, CONSOLE_CMD_MODE_SELF, "SetContrast");
    console_register_cmd(NULL, "GetContrast", GetContrast, CONSOLE_CMD_MODE_SELF, "GetContrast");
    console_register_cmd(NULL, "SetSaturation", SetSaturation, CONSOLE_CMD_MODE_SELF, "SetSaturation");
    console_register_cmd(NULL, "GetSaturation", GetSaturation, CONSOLE_CMD_MODE_SELF, "GetSaturation");
    console_register_cmd(NULL, "SetExposureAuto", SetExposureAuto, CONSOLE_CMD_MODE_SELF, "SetExposureAuto");
    console_register_cmd(NULL, "GetExposureAuto", GetExposureAuto, CONSOLE_CMD_MODE_SELF, "GetExposureAuto");   //默认是3，3是自动，1 是手动
    console_register_cmd(NULL, "SetExposureAbs", SetExposureAbs, CONSOLE_CMD_MODE_SELF, "SetExposureAbs");
    console_register_cmd(NULL, "GetExposureAbs", GetExposureAbs, CONSOLE_CMD_MODE_SELF, "GetExposureAbs");
    console_register_cmd(NULL, "GetFocusAbs", GetFocusAbs, CONSOLE_CMD_MODE_SELF, "GetFocusAbs");  
    console_register_cmd(NULL, "SetFocusAbs", SetFocusAbs, CONSOLE_CMD_MODE_SELF, "SetFocusAbs");   
    console_register_cmd(NULL, "GetFocusAuto", GetFocusAuto, CONSOLE_CMD_MODE_SELF, "GetFocusAuto");  
    console_register_cmd(NULL, "SetFocusAuto", SetFocusAuto, CONSOLE_CMD_MODE_SELF, "SetFocusAuto");   //默认是1， 1是自动，0是手动
    console_register_cmd(NULL, "CaptureOneFrame", CaptureOneFrame, CONSOLE_CMD_MODE_SELF, "CaptureOneFrame");
    console_register_cmd(NULL, "StartVideoRecording", StartVideoRecording, CONSOLE_CMD_MODE_SELF, "Start video recording");
    console_register_cmd(NULL, "StopVideoRecording", StopVideoRecording, CONSOLE_CMD_MODE_SELF, "Stop video recording");
    console_start();
    exit_console(0);
    (void)argc;
    (void)argv;
}
#endif