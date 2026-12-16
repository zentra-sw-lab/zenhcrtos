/*
 * H265 ES 流播放 demo（demo 形态与 h264_es_player 一致）
 *
 * ES 文件格式：每帧前有 4 字节小端帧长，随后为一帧完整码流数据。
 * 可用 hc-examples/source/video-extractor 工具从 mp4/ts 等容器中抽取生成
 * （H265 需用新版的 extractor_hevc）：
 *   extractor_hevc <输入视频文件> <输出ES文件>
 *
 * 使用方法（板端串口控制台）：
 *   mp es_play h265_es_play /media/sda1/video_1920x1080.h265.es
 *   mp es_play h265_es_stop
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <pthread.h>
#include <stdbool.h>

#include "es_decoder.h"

#define QUICK_MODE_ENABLE 0

/* 置 1 后按旋转模式播放（10bit 码流将走 DEC_AND_WTL 路径，内存占用最大） */
#define ROTATE_ENABLE 0
#ifdef ROTATE_ENABLE
#define ROTATE_MODE 1
#else
#define ROTATE_MODE 0
#endif

#define MAX_ES_FRAME_SIZE (1 * 1024 * 1024)

static void *g_p_handle = NULL;
static bool h265_player_running = false;
static pthread_t es_play_tid;
static char h265_path[512];

static void *h265_es_play_thread(void *arg)
{
    char *filename = (char *)arg;
    FILE *fp = NULL;
    uint8_t *video_frame = NULL;
    uint32_t one_frame_size = 0;
    int read_size = 0;
    uint8_t rotate_enable = 0;

#ifdef ROTATE_ENABLE
    rotate_enable = 1;
#endif

    printf("enter play_h265_es\n");
    fp = fopen(filename , "r");
    if( fp == NULL ) {
        printf("%s fail\n" , filename);
        return NULL;
    }

    /* 分辨率按码流实际填写即可，解码器以码流 VPS/SPS 解析结果为准 */
    g_p_handle = h265_decode_init(1920 , 1080 , NULL , 0 ,
                                  rotate_enable , QUICK_MODE_ENABLE , false);
    if( g_p_handle == NULL ) {
        fclose(fp);
        return NULL;
    }

    video_frame = malloc(MAX_ES_FRAME_SIZE);

    while( h265_player_running ) {
        read_size = fread(&one_frame_size , 1 , 4 , fp);
        if( read_size < 4 ) {
            break;
        }
        if( one_frame_size == 0 || one_frame_size > MAX_ES_FRAME_SIZE ) {
            printf("frame size error: %lu\n" , (unsigned long)one_frame_size);
            printf("input must be extractor format (4-byte frame size + frame data),\n"
                   "convert first: ./extractor_hevc <input video> <output es>\n");
            break;
        }
        read_size = fread(video_frame , 1 , one_frame_size , fp);
        if( read_size < (int)one_frame_size ) {
            break;
        }

        h265_decode(g_p_handle , video_frame , one_frame_size , ROTATE_MODE);

        usleep(33 * 1000);
    }

    if( video_frame != NULL ) {
        free(video_frame);
        video_frame = NULL;
    }

    h265_decoder_destroy(g_p_handle);
    g_p_handle = NULL;
    fclose(fp);
    printf("file end\n");
    return NULL;
}

int h265_es_play(int argc , char *argv[])
{
    if( argc != 2 ) {
        printf("Usage: %s <h265 es file>\n" , argv[0]);
        return -1;
    }

    if( g_p_handle && h265_player_running ) {
        h265_player_running = false;
        pthread_join(es_play_tid , NULL);
    }

    strncpy(h265_path , argv[1] , sizeof(h265_path) - 1);
    h265_path[sizeof(h265_path) - 1] = '\0';
    printf("h265_path: %s\n" , h265_path);

    h265_player_running = true;
    if( pthread_create(&es_play_tid , NULL , h265_es_play_thread , h265_path) ) {
        printf("Create es thread error\n");
        h265_player_running = false;
        return -1;
    }
    return 0;
}

int h265_es_stop(int argc , char *argv[])
{
    (void)argc;
    (void)argv;
    if( g_p_handle && h265_player_running ) {
        h265_player_running = false;
        pthread_join(es_play_tid , NULL);
    }
    return 0;
}
