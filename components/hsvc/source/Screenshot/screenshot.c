#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <stdbool.h>
#include <pthread.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <malloc.h>

#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/dis.h>
#include <hcuapi/viddec.h>
#include <hcuapi/fb.h>
#include <hcuapi/gpio.h>
#include <hcuapi/pinpad.h>
#include <dt-bindings/gpio/gpio.h>

#include <kernel/lib/console.h>
#include <nuttx/wqueue.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/lib/libfdt/libfdt.h>

#include <hsvc_property.h>
#include <hsvc_cast_hid.h>
#include <log_inner.h>
#include <hsvc_screenshot.h>
#include <hcuapi/videnc.h>
#include <dirent.h>
#include <sys/statfs.h>
#include <log_inner.h>
#define HSVC_SCREENSHOT_SERVICE "SCREENSHOT"

#define TILE_ROW_SWIZZLE_MASK 3
#define OSD_DEV      "/dev/fb0"
#define DIS_DEV      "/dev/dis"

pthread_t screenshot_thread_id;
struct statfs fs_info;
unsigned char ScreenShot = 0;

unsigned char * y_plane = NULL;
unsigned char * uv_plane = NULL;
unsigned char *copy_p_buf_y = NULL;
unsigned char *copy_p_buf_c = NULL;
unsigned char *osd_buf = NULL;

// #define osd_width 1024    //osd层的宽为 1280
// #define  osd_height 600    //osd层的高为  720

unsigned int  osd_width = 0;    //osd层的宽为 1280
unsigned int    osd_height = 0 ;   //osd层的高为  720

static uint32_t dis_width;
static uint32_t dis_height;

//编码
static int jpeg_enc_fd = -1;
static jpeg_enc_param_t jpeg_enc_param = { 0 };
unsigned char *merge_out_y_buf ;
unsigned char *merge_out_uv_buf ;
unsigned char *copy_dis_layer_buf_y ;
unsigned char *copy_dis_layer_buf_c ;
char filename[256];
int write_jpg_file(unsigned char* jpg_data, size_t data_size, const char* filename);
/*------------------------------------------------------------------------------

    jpeg_open_encoder
        Create and configure an encoder instance.

    Params:
        jpeg_enc_param     - processed comand line options
        pEnc    - place where to save the new encoder instance
    Return:
        0   - for success
        -1  - error

------------------------------------------------------------------------------*/
static int jpeg_open_encoder(jpeg_enc_param_t *jpeg_enc_param, int jpeg_enc_fd)
{
    int ret = 0;

    ret = ioctl(jpeg_enc_fd, VIDENC_START, jpeg_enc_param);
    return ret;
}


static void jpeg_close_encoder(int jpeg_enc_fd)
{
    int ret = 0;

    ret = ioctl(jpeg_enc_fd, VIDENC_STOP, 0);
    close(jpeg_enc_fd);
}
/*------------------------------------------------------------------------------

    jpeg_encod_frame

    Do the encoding.

    Params:
        argc    - number of arguments to the application
        argv    - argument list as provided to the application
        encoder - encoder instance
        jpeg_enc_param     - processed comand line options

    Return:
        0   - for success
        -1  - error

------------------------------------------------------------------------------*/
void separate_uv_data(unsigned char *uv_data, unsigned int size, unsigned char *u_array, unsigned char *v_array) {
    for (int i = 0; i < size; i++) {
        if (i % 2 == 0) {
            v_array[i/2] = uv_data[i];
        } else {
            u_array[i/2] = uv_data[i];
        }
    }
}


static int jpeg_enc_test(void)
{
    int ret;   
    int   src_img_size=0;
    int i;
    struct videnc_buf_info enc_buf_info = { 0 };
    int b = (osd_width + 31) & 0xFFFFFFE0;
    enc_buf_info.input_buf_y_addr = malloc(b*osd_height);
    enc_buf_info.input_buf_u_addr = malloc(b*osd_height/4);
    enc_buf_info.input_buf_v_addr = malloc(b*osd_height/4);

    separate_uv_data(merge_out_uv_buf,b*osd_height/2,enc_buf_info.input_buf_u_addr,enc_buf_info.input_buf_v_addr);
    memcpy(enc_buf_info.input_buf_y_addr, merge_out_y_buf, b*osd_height);

    if(merge_out_y_buf){
        free(merge_out_y_buf);
        merge_out_y_buf=NULL;
        //hsvc_log("free merge_out_y_buf \n");
    }

    if(merge_out_uv_buf){
        free(merge_out_uv_buf);
        merge_out_uv_buf=NULL;
        //hsvc_log("free merge_out_uv_buf \n");
    }

    enc_buf_info.output_buf_size = 0x100000;
    enc_buf_info.output_buf_addr = malloc(enc_buf_info.output_buf_size);
    enc_buf_info.output_stream_len = 0;
    //hsvc_log("enc_buf_info.output_buf_addr 0x%08lx\n",enc_buf_info.output_buf_addr);
    ret = ioctl(jpeg_enc_fd, VIDENC_ENC_FRAME, &enc_buf_info);
    //hsvc_log("enc_buf_info.output_stream_len = %d\n",enc_buf_info.output_stream_len);

    write_jpg_file(enc_buf_info.output_buf_addr, enc_buf_info.output_stream_len, filename);

    if(enc_buf_info.output_buf_addr){
        free(enc_buf_info.output_buf_addr);
        enc_buf_info.output_buf_addr=NULL;
        //hsvc_log("free enc_buf_info.output_buf_addr \n");
    }

    if(enc_buf_info.input_buf_y_addr){
        free(enc_buf_info.input_buf_y_addr);
        enc_buf_info.input_buf_y_addr=NULL;
        //hsvc_log("free enc_buf_info.input_buf_y_addr \n");
    }

    if(enc_buf_info.input_buf_u_addr){
        free(enc_buf_info.input_buf_u_addr);
        enc_buf_info.input_buf_u_addr=NULL;
        //hsvc_log("free enc_buf_info.input_buf_u_addr \n");
    }

    if(enc_buf_info.input_buf_v_addr){
        free(enc_buf_info.input_buf_v_addr);
        enc_buf_info.input_buf_v_addr=NULL;
        //hsvc_log("free enc_buf_info.input_buf_v_addr \n");
    }
    return 0;
}
  
/**
 * YUV420SP格式图像双线性插值缩放函数
 * @param input_y 输入Y分量数据指针
 * @param input_uv 输入UV分量数据指针
 * @param output_y 输出Y分量数据指针
 * @param output_uv 输出UV分量数据指针
 * @param input_width 输入图像宽度
 * @param input_height 输入图像高度
 * @param output_width 输出图像宽度
 * @param output_height 输出图像高度
 * @return 成功返回0，失败返回-1
 */
static int resize_yuv420sp_bilinear(unsigned char *input_y, unsigned char *input_uv,
                                    unsigned char *output_y, unsigned char *output_uv,
                                    int input_width, int input_height,
                                    int output_width, int output_height) {
    // 参数检查
    if (!input_y || !input_uv || !output_y || !output_uv ||
        input_width <= 0 || input_height <= 0 ||
        output_width <= 0 || output_height <= 0) {
        return -1;
    }

    // Y分量缩放
    float x_ratio = (float)(input_width - 1) / output_width;
    float y_ratio = (float)(input_height - 1) / output_height;
    
    for (int y = 0; y < output_height; ++y) {
        for (int x = 0; x < output_width; ++x) {
            float x_src_f = x * x_ratio;
            float y_src_f = y * y_ratio;
            
            int x_src = (int)x_src_f;
            int y_src = (int)y_src_f;
            
            // 边界检查
            if (x_src >= input_width - 1) x_src = input_width - 2;
            if (y_src >= input_height - 1) y_src = input_height - 2;
            
            // 双线性插值计算
            float dx = x_src_f - x_src;
            float dy = y_src_f - y_src;
            
            unsigned char p1 = input_y[y_src * input_width + x_src];
            unsigned char p2 = input_y[y_src * input_width + (x_src + 1)];
            unsigned char p3 = input_y[(y_src + 1) * input_width + x_src];
            unsigned char p4 = input_y[(y_src + 1) * input_width + (x_src + 1)];
            
            float interpolated = p1 * (1 - dx) * (1 - dy) +
                               p2 * dx * (1 - dy) +
                               p3 * (1 - dx) * dy +
                               p4 * dx * dy;
            
            output_y[y * output_width + x] = (unsigned char)interpolated;
        }
    }
    
    // UV分量缩放(宽度为Y分量一半，高度相同)
    int input_uv_width = input_width / 2;
    int input_uv_height = input_height / 2;
    int output_uv_width = output_width / 2;
    int output_uv_height = output_height / 2;
    
    x_ratio = (float)(input_uv_width - 1) / output_uv_width;
    y_ratio = (float)(input_uv_height - 1) / output_uv_height;
    
    for (int y = 0; y < output_uv_height; ++y) {
        for (int x = 0; x < output_uv_width; ++x) {
            float x_src_f = x * x_ratio;
            float y_src_f = y * y_ratio;
            
            int x_src = (int)x_src_f;
            int y_src = (int)y_src_f;
            
            // 边界检查
            if (x_src >= input_uv_width - 1) x_src = input_uv_width - 2;
            if (y_src >= input_uv_height - 1) y_src = input_uv_height - 2;
            
            // 双线性插值计算(U分量)
            float dx = x_src_f - x_src;
            float dy = y_src_f - y_src;
            
            unsigned char p1 = input_uv[y_src * input_uv_width * 2 + x_src * 2];
            unsigned char p2 = input_uv[y_src * input_uv_width * 2 + (x_src + 1) * 2];
            unsigned char p3 = input_uv[(y_src + 1) * input_uv_width * 2 + x_src * 2];
            unsigned char p4 = input_uv[(y_src + 1) * input_uv_width * 2 + (x_src + 1) * 2];
            
            float interpolated_u = p1 * (1 - dx) * (1 - dy) +
                                 p2 * dx * (1 - dy) +
                                 p3 * (1 - dx) * dy +
                                 p4 * dx * dy;
            
            // 双线性插值计算(V分量)
            p1 = input_uv[y_src * input_uv_width * 2 + x_src * 2 + 1];
            p2 = input_uv[y_src * input_uv_width * 2 + (x_src + 1) * 2 + 1];
            p3 = input_uv[(y_src + 1) * input_uv_width * 2 + x_src * 2 + 1];
            p4 = input_uv[(y_src + 1) * input_uv_width * 2 + (x_src + 1) * 2 + 1];
            
            float interpolated_v = p1 * (1 - dx) * (1 - dy) +
                                 p2 * dx * (1 - dy) +
                                 p3 * (1 - dx) * dy +
                                 p4 * dx * dy;
            
            output_uv[y * output_uv_width * 2 + x * 2] = (unsigned char)interpolated_u;
            output_uv[y * output_uv_width * 2 + x * 2 + 1] = (unsigned char)interpolated_v;
        }
    }
    return 0;
}
/***************************************************
 * 函数原型：static int merge_raw_files(int width,int height )
 * 函数功能：将2个相同大小的分辨率的图片，合并成一个
 * 形参：argc ：
 *      argv ：
 * 返回值:int
 * 时间： 2024/7/27
 * *************************************************/
/**
 * 合并两个YUV420SP图像数据
 * @param osd_y_buf OSD Y分量输入缓冲区
 * @param osd_uv_buf OSD UV分量输入缓冲区
 * @param dis_y_buf 显示Y分量输入缓冲区
 * @param dis_uv_buf 显示UV分量输入缓冲区
 * @param out_y_buf 输出Y分量缓冲区
 * @param out_uv_buf 输出UV分量缓冲区
 * @param width 图像宽度
 * @param height 图像高度
 * @return 成功返回0，失败返回-1
 */
static int merge_yuv420sp_files(uint8_t *osd_y_buf, uint8_t *osd_uv_buf,
                               uint8_t *dis_y_buf, uint8_t *dis_uv_buf,
                               uint8_t *out_y_buf, uint8_t *out_uv_buf,
                               int width, int height) {
    // 参数校验
    if (!osd_y_buf || !osd_uv_buf || !dis_y_buf || !dis_uv_buf || 
        !out_y_buf || !out_uv_buf || width <= 0 || height <= 0) {
        hsvc_log(HSVC_LL_ERROR,"Invalid parameters\n");
        return -1;
    }

    //hsvc_log("YUV420SP merge: width=%d, height=%d\n", width, height);
    //hsvc_log("Y plane size=%d, UV plane size=%d\n", width * height, width * height / 2);
    
    int y_size = width * height;
    int uv_size = width * height / 2;
    
    // 处理Y分量：UI层透明区域显示视频层内容
    for (int i = 0; i < y_size; ++i) {
        // UI层Y分量为0时视为完全透明
        if (osd_y_buf[i] == 0) {
            out_y_buf[i] = dis_y_buf[i];
        } 
        // UI层Y分量为128时视为半透明（可根据需求调整阈值）
        else if (osd_y_buf[i] == 128) {
            // 半透明混合：加权平均
            out_y_buf[i] = (osd_y_buf[i] + dis_y_buf[i]) / 2;
        }
        else {
            out_y_buf[i] = osd_y_buf[i];
        }
    }
    
    // 处理UV分量（NV21格式：V在前，U在后）
    for (int i = 0; i < uv_size; i += 2) {
        // 检查UI层UV分量是否表示透明
        // NV21中(128,128)表示无色（灰色）
        if (osd_uv_buf[i] == 128 && osd_uv_buf[i + 1] == 128) {
            // UI层无色，使用视频层色彩
            out_uv_buf[i] = dis_uv_buf[i];     // V分量
            out_uv_buf[i + 1] = dis_uv_buf[i + 1]; // U分量
        }
        // 检查是否接近黑色（表示透明）
        else if (osd_uv_buf[i] < 16 && osd_uv_buf[i + 1] < 16) {
            out_uv_buf[i] = dis_uv_buf[i];
            out_uv_buf[i + 1] = dis_uv_buf[i + 1];
        }
        else {
            // UI层有色彩，使用UI层色彩
            out_uv_buf[i] = osd_uv_buf[i];
            out_uv_buf[i + 1] = osd_uv_buf[i + 1];
        }
    }
    
    //hsvc_log("YUV420SP image merged successfully.\n");
    return 0;
}

static inline int swizzle_tile_row(int dy)
{
    return (dy & ~TILE_ROW_SWIZZLE_MASK) | ((dy & 1) << 1) | ((dy & 2) >> 1);
}

static inline int calc_offset_mapping1(int stride_in_tile , int x , int y)
{
    int tile_x = x >> 4;
    const int tile_y = y >> 5;
    const int dx = x & 15;
    const int dy = y & 31;
    const int sdy = swizzle_tile_row(dy);
    stride_in_tile >>= 4;
    if(tile_x == stride_in_tile)
        tile_x--;
    return (stride_in_tile * tile_y + tile_x) * 512 + (sdy << 4) + dx;
}

static inline int calc_offset_mapping0(int stride_in_tile , int x , int y)
{
    return (y >> 4) * (stride_in_tile << 4) + (x >> 5) * 512 + (y & 15) * 32 + (x & 31);
}

static void get_yuv(unsigned char *p_buf_y ,
                    unsigned char *p_buf_c ,
                    int ori_width ,
                    int ori_height ,
                    int src_x ,
                    int src_y ,
                    unsigned char *y ,
                    unsigned char *u ,
                    unsigned char *v ,
                    int tile_mode)
{
    int width = 0;
    (void)ori_height;
    unsigned int src_offset = 0;

    if(tile_mode == 1)
    {
        width = (ori_width + 15) & 0xFFFFFFF0;

        src_offset = calc_offset_mapping1(width , src_x , src_y);
        *y = *(p_buf_y + src_offset);

        src_offset = calc_offset_mapping1(width , (src_x & 0xFFFFFFFE) , src_y >> 1);
        *u = *(p_buf_c + src_offset);
        *v = *(p_buf_c + src_offset + 1);
    }else if(tile_mode == 2){// yyyyyyyyyyyyyyyy   uvuvuvuvuv
        //*y = *(p_buf_y + ori_width*ori_height + ori_width);
        // *u = *p_buf_c ;
        // *v = *(p_buf_c + 1);
    }else{
        width = (ori_width + 31) & 0xFFFFFFE0;
        src_offset = calc_offset_mapping0(width , src_x , src_y);
        *y = *(p_buf_y + src_offset);
        src_offset = calc_offset_mapping0(width , (src_x & 0xFFFFFFFE) , src_y >> 1);
        *u = *(p_buf_c + src_offset);
        *v = *(p_buf_c + src_offset + 1);
    }
}
static void YUV420(unsigned char *p_buf_y ,
                unsigned  char *p_buf_c ,
                unsigned char *p_buf_y_out ,
                unsigned char *p_buf_c_out ,
                int ori_width ,
                int ori_height,
                int tile_mode)
{ 
    unsigned char cur_y , cur_u , cur_v;

    int x = 0;
    int y = 0;
    int uv_offset = ori_width * ori_height; // UV数据起始位置
    // 处理Y分量
    if(tile_mode == 2){
        //memcpy(p_buf_y_out,p_buf_y,ori_width * ori_height);
    }else{
        for(y = 0; y < ori_height; y++)
        {
            for(x = 0; x < ori_width; x++)
            {
                get_yuv(p_buf_y , p_buf_c ,
                        ori_width , ori_height ,
                        x , y ,
                        &cur_y , &cur_u , &cur_v ,
                        tile_mode);
                
                // 写入Y分量
                *p_buf_y_out++ = cur_y;
            }
        }
    }
    // 处理UV分量（NV21格式，UV交错存储）
    // 只在Y为偶数时存储UV分量
    if(tile_mode == 2){
        //memcpy(p_buf_c_out,p_buf_c,ori_width * ori_height/2);
    }else{
        for(y = 0; y < ori_height; y += 2) // 每两个Y行处理一次UV
        {
            for(x = 0; x < ori_width; x += 2) // 每两个X像素处理一次UV
            {
                // 为每个UV块获取UV值
                get_yuv(p_buf_y , p_buf_c ,
                        ori_width , ori_height ,
                        x , y ,
                        &cur_y , &cur_u , &cur_v ,
                        tile_mode);
                
                // 写入UV分量（NV21格式：V先U后）
                *p_buf_c_out++ = cur_v; // V分量
                *p_buf_c_out++ = cur_u; // U分量
            }
        }
  }
}

/***************************************************
 * 函数原型：static int get_dis_layer_data(void) 
 * 函数功能：获取视频层数据
 * 形参：argc ：
 *      argv ：
 * 返回值:int
 * 时间： 2024/7/27
 * *************************************************/
int process_chunks(unsigned char* input, int input_size, unsigned char* output, int a) {
    int b = (a + 31) & 0xFFFFFFE0; // 在函数内部计算步幅
    int output_index = 0;
    for (int i = 0; i < input_size; i += b) {
        int copy_size = (input_size - i >= a) ? a : (input_size - i);
        memcpy(output + output_index, input + i, copy_size);
        output_index += copy_size;
    }
    return output_index;
}

// 交换数组中相邻的奇数和偶数位置元素
void swap_even_odd(unsigned char *arr, int size) {
    unsigned char temp;
    for (int i = 0; i < size - 1; i += 2) {
        // 交换相邻的两个元素
        temp = arr[i];
        arr[i] = arr[i + 1];
        arr[i + 1] = temp;
    }
}

static int get_dis_layer_data(void) 
{
    int ret = 0;
    int fd = -1;
    struct dis_display_info display_info = { 0 };
    fd = open("/dev/dis" , O_RDWR);
    if(fd < 0)
    {
        printf( "open  /dev/dis error\n");
        return -1;
    }

    display_info.distype = DIS_TYPE_HD;
    ioctl(fd , DIS_GET_DISPLAY_INFO , &display_info);


    dis_width=display_info.info.pic_width;
    dis_height=display_info.info.pic_height;
    if(!dis_width || !dis_height){
        display_info.info.layer = DIS_PIC_LAYER_AUX;
        display_info.distype = DIS_TYPE_HD;
        ioctl(fd , DIS_GET_DISPLAY_INFO , &display_info);

        dis_width=display_info.info.pic_width;
        dis_height=display_info.info.pic_height;
        if(!dis_width || !dis_height){
            return -1;
        }
    }else{
        // printf("\n -----fish main\n");
    }
    copy_p_buf_y = malloc(display_info.info.y_buf_size);
    copy_p_buf_c = malloc(display_info.info.c_buf_size);
    copy_dis_layer_buf_y = malloc(display_info.info.y_buf_size);
    memset(copy_dis_layer_buf_y, 0, display_info.info.y_buf_size);
    memcpy(copy_dis_layer_buf_y, (unsigned char *)(display_info.info.y_buf), display_info.info.y_buf_size);

    copy_dis_layer_buf_c = malloc(display_info.info.c_buf_size);
    memset(copy_dis_layer_buf_c, 0, display_info.info.c_buf_size);
    memcpy(copy_dis_layer_buf_c, (unsigned char *)(display_info.info.c_buf), display_info.info.c_buf_size);
    close(fd); 
    if(display_info.info.de_map_mode == 2){
      process_chunks(copy_dis_layer_buf_y,display_info.info.y_buf_size,copy_p_buf_y,dis_width);
      process_chunks(copy_dis_layer_buf_c,display_info.info.c_buf_size,copy_p_buf_c,dis_width);
      swap_even_odd(copy_p_buf_c,dis_width*dis_height);
    }else{
      YUV420(copy_dis_layer_buf_y, 
         copy_dis_layer_buf_c,
         copy_p_buf_y,copy_p_buf_c,
         dis_width,dis_height,
         display_info.info.de_map_mode);
    }
// save_yuv420sp_to_file(copy_p_buf_y, dis_width*dis_height,filenamedis);
// save_yuv420sp_uv_to_file(copy_p_buf_c,dis_width*dis_height,filenamedisUV);
    // 释放旧的RGBA缓冲区
    if(copy_dis_layer_buf_y){
        free(copy_dis_layer_buf_y);
        copy_dis_layer_buf_y=NULL;
        //hsvc_log("free copy_dis_layer_buf_y \n");
    }
    // 释放旧的RGBA缓冲区
    if(copy_dis_layer_buf_c){
        free(copy_dis_layer_buf_c);
        copy_dis_layer_buf_c=NULL;
        //hsvc_log("free copy_dis_layer_buf_c \n");
    }
    return 0;
}


// YUV420SP格式转换函数，Y和UV分两个数组存储
static void rgba_to_yuv420sp_separate(uint8_t* rgba, uint8_t* y_plane, uint8_t* uv_plane, int width, int height) {
    int y_size = width * height;
    int uv_size = y_size / 4; // UV分量大小
    
    // 转换Y分量
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int idx = (y * width + x) * 4;
            uint8_t r = rgba[idx];
            uint8_t g = rgba[idx + 1];
            uint8_t b = rgba[idx + 2];
            
            // RGB转YUV公式
            int Y = (int)(0.299f * r + 0.587f * g + 0.114f * b);
            y_plane[y * width + x] = (uint8_t)(Y < 0 ? 0 : (Y > 255 ? 255 : Y));
        }
    }
    
    // 转换UV分量(每2x2像素采样一次，交错存储)
    for (int y = 0; y < height; y += 2) {
        for (int x = 0; x < width; x += 2) {
            // 取2x2区域的平均值
            int idx1 = (y * width + x) * 4;
            int idx2 = (y * width + (x + 1)) * 4;
            int idx3 = ((y + 1) * width + x) * 4;
            int idx4 = ((y + 1) * width + (x + 1)) * 4;
            
            uint8_t r1 = rgba[idx1], g1 = rgba[idx1 + 1], b1 = rgba[idx1 + 2];
            uint8_t r2 = rgba[idx2], g2 = rgba[idx2 + 1], b2 = rgba[idx2 + 2];
            uint8_t r3 = rgba[idx3], g3 = rgba[idx3 + 1], b3 = rgba[idx3 + 2];
            uint8_t r4 = rgba[idx4], g4 = rgba[idx4 + 1], b4 = rgba[idx4 + 2];
            
            // 计算平均RGB值
            uint8_t avg_r = (r1 + r2 + r3 + r4) / 4;
            uint8_t avg_g = (g1 + g2 + g3 + g4) / 4;
            uint8_t avg_b = (b1 + b2 + b3 + b4) / 4;
            
            // RGB转UV公式
            int U = (int)(-0.147f * avg_r - 0.289f * avg_g + 0.436f * avg_b + 128);
            int V = (int)(0.615f * avg_r - 0.515f * avg_g - 0.100f * avg_b + 128);
            
            // UV交错存储在同一个平面中
            int uv_idx = (y / 2) * (width / 2) + (x / 2);
            uv_plane[uv_idx * 2] = (uint8_t)(U < 0 ? 0 : (U > 255 ? 255 : U));     // U分量
            uv_plane[uv_idx * 2 + 1] = (uint8_t)(V < 0 ? 0 : (V > 255 ? 255 : V)); // V分量
        }
    }
}

static int get_osd_layer_data(void)  
{    
    if(!osd_buf){
        //hsvc_log("malloc osd_buf\n");
        osd_buf=malloc(osd_width * osd_height *4);
        memset(osd_buf, 0, osd_width * osd_height *4); 
    }

    int infd = open(OSD_DEV, O_RDONLY);
    if(infd <0){
        //hsvc_log("open fail \n");
        return -1;
    }

    uint32_t sizenum = read(infd, osd_buf, osd_width * osd_height *4);
    if (sizenum != osd_width * osd_height *4) {
        //hsvc_log("read sizenum =%ld\n",sizenum);
    }

    close(infd);

    y_plane = (uint8_t*)malloc(osd_width * osd_height);
    uv_plane = (uint8_t*)malloc(osd_width * osd_height / 2);

    // 转换RGBA到YUV420
    rgba_to_yuv420sp_separate(osd_buf,y_plane,uv_plane,osd_width,osd_height);

    // 释放旧的RGBA缓冲区
    if(osd_buf){
        free(osd_buf);
        osd_buf=NULL;
        //hsvc_log("free osd_buf \n");
    }

    return 0;
}


/**
 * 将YUV420SP格式数据保存到文件
 * @param y_array Y分量数组指针
 * @param uv_array UV分量数组指针
 * @param width 图像宽度
 * @param height 图像高度
 * @param filename 输出文件名
 * @return 0表示成功，非0表示失败
 */
int save_yuv420sp_to_file(unsigned char* y_array,                      
                          int size, 
                          const char* filename) {
    FILE* fp = NULL;
    
    // 参数检查
    if (!y_array ||  !filename  ) {
        return -1;
    }
    
    // 打开文件进行二进制写入
    fp = fopen(filename, "wb");
    if (!fp) {
        perror("无法打开文件");
        return -2;
    }
    
    // 写入Y分量数据
    if (fwrite(y_array, sizeof(unsigned char), size, fp) != size) {
        fclose(fp);
        return -3;
    }
    
    // 关闭文件
    fclose(fp);
    return 0;
}


int save_yuv420sp_uv_to_file( 
                          unsigned char* uv_array, 
                          int size,  
                          const char* filename) {
    FILE* fp = NULL;
    
    // 参数检查
    if (!uv_array || !filename) {
        return -1;
    }
    
    
    // 打开文件进行二进制写入
    fp = fopen(filename, "wb");
    if (!fp) {
        perror("无法打开文件");
        return -2;
    }
    
    // // 写入Y分量数据
    // if (fwrite(y_array, sizeof(unsigned char), y_size, fp) != y_size) {
    //     fclose(fp);
    //     return -3;
    // }
    
    // 写入UV分量数据
    if (fwrite(uv_array, sizeof(unsigned char), size, fp) != size) {
        fclose(fp);
        return -4;
    }
    
    // 关闭文件
    fclose(fp);
    return 0;
}


/**
 * 将JPG数据写入文件
 * @param jpg_data JPG二进制数据指针
 * @param data_size JPG数据大小(字节)
 * @param filename 输出文件名
 * @return 0成功，-1失败
 */
int write_jpg_file(unsigned char* jpg_data, size_t data_size, const char* filename) {
    // 参数检查
    if (!jpg_data || !filename || data_size == 0) {
        hsvc_log(HSVC_LL_ERROR,"Invalid parameters\n");
        return -1;
    }

    // 打开文件用于二进制写入
    FILE* file = fopen(filename, "wb");
    if (!file) {
        hsvc_log(HSVC_LL_ERROR,"Failed to create file: %s\n", filename);
        return -1;
    }

    // 将JPG数据写入文件
    size_t written = fwrite(jpg_data, 1, data_size, file);
    if (written != data_size) {
        hsvc_log(HSVC_LL_ERROR,"Write incomplete. Expected: %zu bytes, Written: %zu bytes\n", data_size, written);
        fclose(file);
        return -1;
    }

    // 关闭文件
    fclose(file);
    hsvc_log(HSVC_LL_DEBUG,"Successfully wrote %zu bytes to %s\n", data_size, filename);
    return 0;
}

static int capture_osd_dis_to_bmp(char *argv)
{
    get_osd_layer_data();
    get_dis_layer_data();

    if(dis_width == 0 || dis_height == 0){
        if(copy_p_buf_y){
            free(copy_p_buf_y);
            copy_p_buf_y=NULL;
            // printf("free copy_p_buf_y %d\n",__LINE__);
        }

        if(copy_p_buf_c){
            free(copy_p_buf_c);
            copy_p_buf_c=NULL;
            //hsvc_log("free copy_p_buf_c \n");
        }

       if(y_plane){
            free(y_plane);
            y_plane=NULL;
            //hsvc_log("free y_plane \n");
        }

        if(uv_plane){
            free(uv_plane);
            uv_plane=NULL;
            //hsvc_log("free uv_plane \n");
        }

        return 0;
    }
    //  save_yuv420sp_to_file(y_plane,uv_plane,osd_width,osd_height,filenameosd);
    //  save_yuv420sp_to_file(copy_p_buf_y,copy_p_buf_c,dis_width,dis_height,filenamedis);

    merge_out_y_buf = (unsigned char*)malloc(osd_width * osd_height);
    merge_out_uv_buf = (unsigned char*)malloc(osd_width * osd_height / 2);

    if(dis_width != osd_width || dis_height != osd_height){   //如果osd层分辨率 不等于 视频层分辨率
        // hsvc_log("dis_width = %ld dis_height = %ld\n",dis_width,dis_height);
        // hsvc_log("osd_width = %ld osd_height = %ld\n",osd_width,osd_height);
        //hsvc_log("If the osd layer resolution is not equal to the video layer resolution\n");
        unsigned char *output_y = (unsigned char*)malloc(osd_width * osd_height);
        unsigned char *output_uv = (unsigned char*)malloc(osd_width * osd_height / 2);
        resize_yuv420sp_bilinear(copy_p_buf_y,copy_p_buf_c,output_y,output_uv,dis_width,dis_height,osd_width,osd_height);
        if(copy_p_buf_y){
            free(copy_p_buf_y);
            copy_p_buf_y=NULL;
            //hsvc_log("free copy_p_buf_y \n");
        }

        if(copy_p_buf_c){
            free(copy_p_buf_c);
            copy_p_buf_c=NULL;
            //hsvc_log("free copy_p_buf_c \n");
        }
         //  save_yuv420sp_to_file(output_y,output_uv,osd_width,osd_height,argv);
         merge_yuv420sp_files(y_plane,uv_plane,output_y,output_uv,merge_out_y_buf,merge_out_uv_buf,osd_width,osd_height);

        if(output_y){
            free(output_y);
            output_y=NULL;
            //hsvc_log("free output_y \n");
         }
         if(output_uv){
            free(output_uv);
            output_uv=NULL;
            //hsvc_log("free output_uv \n");
         }
     }else{
        //hsvc_log("If the osd layer resolution is equal to the video layer resolution\n");
        merge_yuv420sp_files(y_plane,uv_plane,copy_p_buf_y,copy_p_buf_c,merge_out_y_buf,merge_out_uv_buf,osd_width,osd_height);
     }
       //save_yuv420sp_to_file(merge_out_y_buf,merge_out_uv_buf,osd_width,osd_height,filenamemery);
       if(y_plane){
            free(y_plane);
            y_plane=NULL;
            //hsvc_log("free y_plane \n");
        }

        if(uv_plane){
            free(uv_plane);
            uv_plane=NULL;
            //hsvc_log("free uv_plane \n");
        }

       if(copy_p_buf_y){
            free(copy_p_buf_y);
            copy_p_buf_y=NULL;
            //hsvc_log("free copy_p_buf_y \n");
        }

        if(copy_p_buf_c){
            free(copy_p_buf_c);
            copy_p_buf_c=NULL;
            //hsvc_log("free copy_p_buf_c \n");
        }

     if(osd_width%32){//kuan no 32     (a + 31) & 0xFFFFFFE0
        int b = (osd_width + 31) & 0xFFFFFFE0;
        unsigned char *merge_y = (unsigned char*)malloc(osd_width * osd_height);
        unsigned char *omerge_uv = (unsigned char*)malloc(osd_width * osd_height / 2);

        memcpy(merge_y, (unsigned char *)(merge_out_y_buf), osd_width * osd_height);
        memcpy(omerge_uv, (unsigned char *)(merge_out_uv_buf),osd_width * osd_height / 2);
       if(merge_out_y_buf){
            free(merge_out_y_buf);
            merge_out_y_buf=NULL;
            //hsvc_log("free merge_out_y_buf \n");
        }
        if(merge_out_uv_buf){
            free(merge_out_uv_buf);
            merge_out_uv_buf=NULL;
            //hsvc_log("free merge_out_uv_buf \n");
        }
        merge_out_y_buf = (unsigned char*)malloc(b * osd_height);
        merge_out_uv_buf = (unsigned char*)malloc(b * osd_height / 2);

        resize_yuv420sp_bilinear(merge_y,omerge_uv,merge_out_y_buf,merge_out_uv_buf,osd_width,osd_height,b,osd_height);
       if(merge_y){
            free(merge_y);
            merge_y=NULL;
            //hsvc_log("free merge_out_y_buf \n");
        }

        if(omerge_uv){
            free(omerge_uv);
            omerge_uv=NULL;
            //hsvc_log("free merge_out_uv_buf \n");
        }
     }
       //save_yuv420sp_to_file(merge_out_y_buf,merge_out_uv_buf,osd_width,osd_height,filenamemery);
       jpeg_enc_test();   

       if(merge_out_y_buf){
            free(merge_out_y_buf);
            merge_out_y_buf=NULL;
            //hsvc_log("free merge_out_y_buf \n");
        }

        if(merge_out_uv_buf){
            free(merge_out_uv_buf);
            merge_out_uv_buf=NULL;
            //hsvc_log("free merge_out_uv_buf \n");
        }
}



static void *car_screenshot_thread(void *arg)
{

    time_t rawtime;
    struct tm *timeinfo;
    char buffer[80];
    char full_path[80];
    DIR *dir;
    struct dirent *ptr;
    char mSdPath[48] = { 0 };
    unsigned char devices = 0;

    static int np = -1;
    int ret = 0;
    int xres;
    int yres;

    np = fdt_get_node_offset_by_path("/hcrtos/fb0");
    if(np < 0){
        printf(" fdt_get_node_offset_by_path failed\n");
        return -1;
    }
    ret = fdt_get_property_u_32_index(np, "xres", 0, &xres);
    if(ret != 0){
        printf(" fdt_get_property_u_32_index status failed\n");
    }
    ret = fdt_get_property_u_32_index(np, "yres", 0, &yres);
    if(ret != 0){
        printf(" fdt_get_property_u_32_index status failed\n");
    }
    printf("\n xres = %d yres = %d \n",xres,yres);
    osd_width = xres;
    osd_height = yres;
    usleep(5000000);
    jpeg_enc_fd = open("/dev/jpeg_enc", O_RDWR);
    if (jpeg_enc_fd < 0) {
        hsvc_log(HSVC_LL_ERROR,"NO JPEG ENC DEV\n");
        return -1;
    }

    /* Parse command line parameters */
    jpeg_enc_param.width = (osd_width%32)?((osd_width / 32) + 1) * 32:osd_width;
    printf("\njpeg_enc_param.width = %d\n",jpeg_enc_param.width);
    jpeg_enc_param.height = osd_height;
    jpeg_enc_param.src_format = JPEG_ENC_SRC_FMT_420;
    jpeg_enc_param.mapping_mode = JPEG_ENC_SRC_TILE_YUV_PLANNER;
    jpeg_enc_param.pitch = jpeg_enc_param.width;
    /* Encoder initialization */
    if (jpeg_open_encoder(&jpeg_enc_param, jpeg_enc_fd) != 0) {
        return -1;
    } 

    //hsvc_log("slave car_screenshot_thread start\n");
    while(1){
        if((ScreenShot == true)){
         if ((dir = opendir("/media")) == NULL) {
                //发送数据，请插入sd卡或u盘
            Topic topic = TOPIC_HSVC_SCREENSHOT_NOTIFY;
            HsvcScreenshotNotifyTopic notify = {0};
            notify.notifyType = HSVC_Screenshto_NOTIFY_Return;
            notify.screenshotdata.dat = HSVC_SCREENSHOT_NO_CARD;  
            SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
            ScreenShot = false;
            continue;
         }
           while ((ptr = readdir(dir)) != NULL) {
                if (strcmp(ptr->d_name, ".") == 0 || strcmp(ptr->d_name, "..") == 0)
                    continue;
                devices ++ ;
                char fullPath[80];
                struct stat st;
                snprintf(fullPath, sizeof(fullPath), "/media/%s", ptr->d_name);
                if (stat(fullPath, &st) == 0 && S_ISDIR(st.st_mode)) {
                    if (strstr(ptr->d_name, "mmc")) {
                        snprintf(mSdPath, sizeof(mSdPath), "/media/%s", ptr->d_name);
                        //hsvc_log("[car_screenshot_thread] Refresh: Found SD card at %s\n", mSdPath);
                        snprintf(full_path, sizeof(full_path), "%s/%s", mSdPath, "pic");
                        if((stat(full_path, &st) == 0) && (S_ISDIR(st.st_mode))){
                             continue;
                        }else{
                           if (mkdir(full_path, 0755) == 0) {
                               hsvc_log(HSVC_LL_DEBUG,"成功创建文件夹 '%s'\n", full_path);
                            }else {
                               hsvc_log(HSVC_LL_DEBUG,"创建文件夹 '%s' 失败\n", full_path);                              
                            }
                        }
                    }else{
                        snprintf(mSdPath, sizeof(mSdPath), "/media/%s", ptr->d_name);
                        //hsvc_log("[car_screenshot_thread] Refresh: Found SD card at %s\n", mSdPath);
                        snprintf(full_path, sizeof(full_path), "%s/%s", mSdPath, "pic");
                        if((stat(full_path, &st) == 0) && (S_ISDIR(st.st_mode))){
                             continue;
                        }else{
                           if (mkdir(full_path, 0755) == 0) {
                               hsvc_log(HSVC_LL_DEBUG,"成功创建文件夹 '%s'\n", full_path);
                            }else {
                               hsvc_log(HSVC_LL_DEBUG,"创建文件夹 '%s' 失败\n", full_path);                              
                            }
                        }
                    }
                }
          }
            closedir(dir);
           //printf("\n --------fish devices = %d \n",devices);
          if(devices == 0){
             //发送数据，请插入sd卡或u盘
            Topic topic = TOPIC_HSVC_SCREENSHOT_NOTIFY;
            HsvcScreenshotNotifyTopic notify = {0};
            notify.notifyType = HSVC_Screenshto_NOTIFY_Return;
            notify.screenshotdata.dat = HSVC_SCREENSHOT_NO_CARD;  
            SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
            ScreenShot = false;
            continue;
         }
            devices = 0;

         if ((statfs(mSdPath, &fs_info) == 0) && (fs_info.f_bfree >= 100)){
            //hsvc_log("文件系统中空闲块数 (f_bfree): %ld\n", (long)fs_info.f_bfree);
            time(&rawtime);
            timeinfo = localtime(&rawtime);
            strftime(buffer, sizeof(buffer), "%Y%m%d_%H%M%S", timeinfo);
            if(strstr(full_path, "mmc")){
              Topic topic = TOPIC_HSVC_SCREENSHOT_NOTIFY;
              HsvcScreenshotNotifyTopic notify = {0};
              notify.notifyType = HSVC_Screenshto_NOTIFY_Return;
              notify.screenshotdata.dat = HSVC_SCREENSHOT_STORAGE_SD;  
              SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
            }else{
              Topic topic = TOPIC_HSVC_SCREENSHOT_NOTIFY;
              HsvcScreenshotNotifyTopic notify = {0};
              notify.notifyType = HSVC_Screenshto_NOTIFY_Return;
              notify.screenshotdata.dat = HSVC_SCREENSHOT_STORAGE_USB;  
              SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
            }
            snprintf(filename, sizeof(filename), "%s/%s.jpg", full_path,buffer);
            // snprintf(filenamedis, sizeof(filenamedis), "%s/%sy.yuv", full_path,buffer);
            // snprintf(filenamedisUV, sizeof(filenamedisUV), "%s/%suv.yuv", full_path,buffer);
            capture_osd_dis_to_bmp(filename);
         }else{
             //发送数据，储存已满
            Topic topic = TOPIC_HSVC_SCREENSHOT_NOTIFY;
            HsvcScreenshotNotifyTopic notify = {0};
            notify.notifyType = HSVC_Screenshto_NOTIFY_Return;
            notify.screenshotdata.dat = HSVC_SCREENSHOT_STORAGE_FULL;  
            SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
            ScreenShot = false;
         }
      }
    usleep(1000000);
    // usleep(1250000);
    }

    jpeg_close_encoder(jpeg_enc_fd);
    jpeg_enc_fd = -1;

    //hsvc_log("slave car_screenshot_thread stop\n");
    return NULL;
}


int car_screenshot_init(void)
{
    pthread_attr_t attr;
    /* create screenshot thread */
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
    if(pthread_create(&screenshot_thread_id, &attr, car_screenshot_thread, NULL)) {
        hsvc_log(HSVC_LL_ERROR," car_screenshot_init create failed\n" );
    }
    pthread_attr_destroy(&attr);
    return 0;
}


static BOOL MessageHandle(Service *service, Request *msg)
{
    int ret;
    switch(msg->msgId) {
        case  HSVC_SCREENSHOT_MSG_START:{
            ScreenShot = true;
            ret = ScreenShot;
            Response response = { .data = (void *)ret, .len = 0 };
            SAMGR_SendResponse(msg, &response);
            break;
       }
       case  HSVC_SCREENSHOT_MSG_STOP:{
            ScreenShot = false;
            ret = ScreenShot;
            Response response = { .data = (void *)ret, .len = 0 };
            SAMGR_SendResponse(msg, &response);
        break;
       }      
        default:
        break;
      }
    return TRUE;
}

static BOOL Initialize(Service *service, Identity identity)
{
    (void)service;
    (void)identity;
    /* add hsvc bt topic , other hsvc need subscribe topic
     * bt connect / discon Publish by this topic */
    // Topic topic = TOPIC_HSVC_REVERSE_NOTIFY;
    car_screenshot_init();
    return TRUE;
}

static const char *GetName(Service *service)
{
    (void)service;
    return HSVC_SCREENSHOT_SERVICE;
}


static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
	(void)service;
	return config;
}

static Service g_ScreenshotService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_ScreenshotService);
	hsvc_log(HSVC_LL_NOTICE, "Register g_Screenshot Service");
}

SYSEX_SERVICE_INIT(Init);
