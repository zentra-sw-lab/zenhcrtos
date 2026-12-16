#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>

#ifdef __linux__
#include <termios.h>
#include <signal.h>
#include "console.h"
#include <autoconf.h>
#else
#include <generated/br2_autoconf.h>
#include <kernel/io.h>
#include <kernel/lib/console.h>
#include <kernel/completion.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/lib/libfdt/libfdt.h>
#include <kernel/lib/crc32.h>
#include <kernel/module.h>
#include <kernel/vfs.h>
#endif

#include <stdio.h>
#include <getopt.h>
#include <malloc.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/hdmi_rx.h>
#include <hcuapi/vidmp.h>
#include <hcuapi/dis.h>
#include <hcuapi/viddec.h>
#include <hcuapi/hdmi_cec.h>
#include <stdlib.h>
#include <hcuapi/codec_id.h>
#include <hcuapi/snd.h>
#include <hcuapi/audsink.h>
#include <stdlib.h>
#include <hcuapi/gpio.h>
#include <sys/mount.h>
#include <sys/time.h>
#include "hdmi_rx_muxer.h"
#include "tables.h"

#include <libavutil/pixdesc.h>
#include <libavutil/dict.h>
#include <libavutil/fifo.h>
#include <libavutil/time.h>
#include <libavutil/opt.h>
#include <libavutil/eval.h>
#include <libavutil/avstring.h>
#include <libavutil/intreadwrite.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>

#define AUDIO_SAMPLERATE 44100  // 16000
#define VIDEO_TIMEBASE 1000000  // us
#define VIDEO_FPS   20          // 20 fps
#define AUDIO_FRAME_SIZE 2048   // 46.43ms --> read audio data 8192 Bytes
#define FLAC_MAX_BLOCKSIZE 65535
#define VIDEO_WIDTH 1920
#define VIDEO_HEIGHT 1080
#define MAX_RECORD_TIME 120000  // 120s
//#define ENCODE_SUBTITLE

typedef struct mp4_muxer {
    AVFormatContext *fmt_ctx;
    AVStream *audio_stream;
    AVStream *video_stream;
    AVCodec *audio_codec;
    AVCodecContext *audio_codec_ctx;
    AVFrame*  audio_frame;
    AVPacket* audio_pkt;
    AVPacket* video_pkt;
#ifdef  ENCODE_SUBTITLE
    AVStream *subtitle_stream;
    AVCodec *subtitle_codec;
    AVCodecContext *subtitle_codec_ctx;
    AVPacket* subtitle_pkt;
    AVSubtitle* subtitle;
#endif
} mp4_muxer;

static AvPktHd video_hdr = { 0 };
static AvPktHd audio_hdr = { 0 };
static int is_stop_mux = 0;
static int last_pts_flag = 0;
static int audio_mute_flag = 0;
static int audio_head = 0;
static int video_head = 0;
static double audio_pts = 0;
static double video_pts = 0;
static int64_t video_pkt_pts = 0;
static int file_num = 1;
char filepath[512];
char filedir[512];
int record_time = 0;

#ifdef  ENCODE_SUBTITLE
char time_string[100];
#endif

static int rx_fd = -1;
static int vkshm_fd = -1;
static int akshm_fd = -1;
static unsigned int stop_mode = 0;
static video_pbp_mode_e g_pbp_mode = 0;
static struct kshm_info audio_read_hdl = { 0 };
static struct kshm_info video_read_hdl = { 0 };
static struct hdmi_rx_display_info dis_info = {DIS_TYPE_HD, DIS_LAYER_MAIN};

int open_hdmi_rx_device();
int close_hdmi_rx_device();
int hdmi_rx_set_enc_table(); // set encoder quality
int write_audio_data(mp4_muxer *mp4_muxer);
int write_video_data(mp4_muxer *mp4_muxer);
int write_null_audio_data(mp4_muxer *mp4_muxer, int time_ms);
int open_mp4_muxer(mp4_muxer* mp4_muxer);
int close_mp4_muxer(mp4_muxer* mp4_muxer);
int write_mp4(mp4_muxer* mp4_muxer);
#ifdef  ENCODE_SUBTITLE
int get_system_time();
int write_subtitle_data(mp4_muxer *mp4_muxer);
#endif

int terminate_mp4_muxer()
{
    printf("stop recording.\n");
    is_stop_mux = 1;
    return 0;
}

int mp4_mux(muxer_info *muxer_info)
{
    int ret = 0;
    mp4_muxer *mp4_muxer = av_mallocz(sizeof(struct mp4_muxer));
    if (!mp4_muxer)
        return 0;
    memset(filepath, '\0', 512);
    memset(filedir, '\0', 512);
    ret = open_hdmi_rx_device();
    if (ret < 0) {
        printf("open hdmi rx device failed.\n");
        goto end;
    }
    if (muxer_info->record_time_ms <= 0) {
        memcpy(filedir, muxer_info->filepath, strlen(muxer_info->filepath));
        record_time = MAX_RECORD_TIME;
        while (!is_stop_mux) {
            sprintf(filepath, "%s%d.mp4", filedir, file_num++);
            printf("filepath:%s\n", filepath);
            if (write_mp4(mp4_muxer)) {
                goto end;
            }
            memset(filepath, '\0', 512);
        }
    } else {
        memcpy(filepath, muxer_info->filepath, strlen(muxer_info->filepath));
        record_time = muxer_info->record_time_ms;
        printf("filepath:%s\n", filepath);
        write_mp4(mp4_muxer);
    }
end:
    system("sync");
    is_stop_mux = 0;
    if (mp4_muxer)
        av_freep(&mp4_muxer);
    close_hdmi_rx_device();
    return 0;
}

int write_mp4(mp4_muxer* mp4_muxer)
{
    int ret = 0;
    int diff_pts = 0;
    ret = open_mp4_muxer(mp4_muxer);
    if (ret < 0) {
        printf("open mp4 muxer failed.\n");
        goto end;
    }
    printf("----------start mux mp4----------\n");
    printf("record time:%ds\n", record_time / 1000);
    while (!is_stop_mux) {
        if (audio_pts <= video_pts && audio_mute_flag < 5) {
            if (!write_audio_data(mp4_muxer))
                audio_mute_flag++;
            else
                audio_mute_flag = 0;
        } else {
            ret = write_video_data(mp4_muxer);
        #ifdef  ENCODE_SUBTITLE
            if (ret && (video_pkt_pts % VIDEO_TIMEBASE == 0)) {
                write_subtitle_data(mp4_muxer);
            }
        #endif
        }
        if (audio_mute_flag >= 5) {
            diff_pts = video_pts - audio_pts;
            if (diff_pts >= 50) {
                write_null_audio_data(mp4_muxer, diff_pts);
                audio_mute_flag = 0;
            }
        }
        if (video_pts >= record_time)
            break;
    }
end:
    close_mp4_muxer(mp4_muxer);
    printf("----------end mux mp4----------\n");

    return ret;
}

int write_null_audio_data(mp4_muxer *mp4_muxer, int time_ms)
{
    int ret = 0;
    int nb_samples = AUDIO_SAMPLERATE * time_ms / 1000;
    int read_size  = nb_samples * 4;
    AVFrame* audio_null_frame = av_frame_alloc();
    if (!audio_null_frame) {
        printf("malloc frame failed.\n");
        return 0;
    }
    audio_null_frame->nb_samples = nb_samples;
    audio_null_frame->format = mp4_muxer->audio_codec_ctx->sample_fmt;
    audio_null_frame->channel_layout = mp4_muxer->audio_codec_ctx->channel_layout;
    audio_null_frame->pts = mp4_muxer->audio_frame->pts;
    //printf("audio_pts:%.2f, video_pts:%.2f, write null packet, time:%d ms\n", audio_pts, video_pts, time_ms);
    if (av_frame_get_buffer(audio_null_frame, 0) == AVERROR(EINVAL)) {
        printf("get frame buffer failed.\n");
        return 0;
    }
    memset(audio_null_frame->data[0], 0, read_size);

    if (avcodec_send_frame(mp4_muxer->audio_codec_ctx, audio_null_frame) < 0) {
       printf("avcodec send null audio frame failed.\n");
       goto fail;
    }
    while (avcodec_receive_packet(mp4_muxer->audio_codec_ctx, mp4_muxer->audio_pkt) == 0) {
       mp4_muxer->audio_pkt->stream_index = mp4_muxer->audio_stream->index;
       if (av_interleaved_write_frame(mp4_muxer->fmt_ctx, mp4_muxer->audio_pkt) < 0) {
           printf("write null audio frame failed.\n");
           goto fail;
       }
       av_packet_unref(mp4_muxer->audio_pkt);
    }
    mp4_muxer->audio_frame->pts += audio_null_frame->nb_samples;
    audio_pts += (double)read_size * 1000 / AUDIO_SAMPLERATE / 4;;
    ret = 1;
fail:
    if (audio_null_frame)
        av_frame_free(&audio_null_frame);
    return ret;
}


int write_audio_data(mp4_muxer *mp4_muxer)
{
    /* read audio data */
    if (!audio_head && read(akshm_fd, &audio_hdr, sizeof(AvPktHd)) == sizeof(AvPktHd)) {
        audio_head = 1;
    }
    if (audio_head && read(akshm_fd, mp4_muxer->audio_frame->data[0], audio_hdr.size) == audio_hdr.size) {
        audio_head = 0;
        if (avcodec_send_frame(mp4_muxer->audio_codec_ctx, mp4_muxer->audio_frame) < 0) {
            printf("avcodec send audio frame failed.\n");
        }
        while (avcodec_receive_packet(mp4_muxer->audio_codec_ctx, mp4_muxer->audio_pkt) == 0) {
            mp4_muxer->audio_pkt->stream_index = mp4_muxer->audio_stream->index;
            if (av_interleaved_write_frame(mp4_muxer->fmt_ctx, mp4_muxer->audio_pkt) < 0) {
                printf("write audio frame failed.\n");
            }
            av_packet_unref(mp4_muxer->audio_pkt);
        }
        mp4_muxer->audio_frame->pts += mp4_muxer->audio_frame->nb_samples;
        audio_pts += (double)audio_hdr.size * 1000 / AUDIO_SAMPLERATE / 4;
        return 1;
    }
    return 0;
}

int write_video_data(mp4_muxer *mp4_muxer)
{
    if (!video_head && read(vkshm_fd, &video_hdr, sizeof(AvPktHd)) == sizeof(AvPktHd)) {
        video_head = 1;
        // drop video frame
        if (last_pts_flag == (video_hdr.pts % 1000) / 50) {
	    // used when kshm supports passing in null pointers to quickly lose data
            while(read(vkshm_fd, NULL, video_hdr.size) != video_hdr.size);
            video_head = 0;
        }
        last_pts_flag = (video_hdr.pts % 1000) / 50;
        if (video_head) {
            if (av_new_packet(mp4_muxer->video_pkt, video_hdr.size) < 0) {
                printf("new video packet failed.\n");
                av_packet_unref(mp4_muxer->video_pkt);
            }
        }
    }
    if (video_head && read(vkshm_fd, mp4_muxer->video_pkt->data, video_hdr.size) == video_hdr.size) {
        video_head = 0;
        mp4_muxer->video_pkt->stream_index = mp4_muxer->video_stream->index;
        mp4_muxer->video_pkt->pts = video_pkt_pts;
        mp4_muxer->video_pkt->dts = video_pkt_pts;
        video_pkt_pts += VIDEO_TIMEBASE / VIDEO_FPS;
        if (av_interleaved_write_frame(mp4_muxer->fmt_ctx, mp4_muxer->video_pkt) < 0) {
            printf("write video pkt failed.\n");
        }
        av_packet_unref(mp4_muxer->video_pkt);
        video_pts += VIDEO_TIMEBASE / VIDEO_FPS / 1000;
        //if ((int)video_pts % (record_time / 100) == 0) {
        //    printf("\033[1A");
		//	fflush(stdout);
		//	printf("\033[K");
		//	fflush(stdout);
		//	printf("progress:%d\n", (int)video_pts / (record_time / 100));
		//	fflush(stdout);
        //}
        //printf("audio_pts:%.2f, video_pts:%.2f\n", audio_pts, video_pts);
        return 1;
    }
    return 0;
}

#ifdef  ENCODE_SUBTITLE
int write_subtitle_data(mp4_muxer *mp4_muxer)
{
    int encodesize;
    get_system_time();
    encodesize = avcodec_encode_subtitle(mp4_muxer->subtitle_codec_ctx, time_string, strlen(time_string), mp4_muxer->subtitle);
    mp4_muxer->subtitle_pkt->data = time_string;
    mp4_muxer->subtitle_pkt->stream_index = mp4_muxer->subtitle_stream->index;
    mp4_muxer->subtitle_pkt->size = encodesize;
    mp4_muxer->subtitle_pkt->pts = video_pkt_pts;
    mp4_muxer->subtitle_pkt->dts = video_pkt_pts;
    mp4_muxer->subtitle_pkt->duration = VIDEO_TIMEBASE;

    if (av_interleaved_write_frame(mp4_muxer->fmt_ctx, mp4_muxer->subtitle_pkt) < 0) {
        printf("Failed to write subtitle packet\n");
    }
    av_packet_unref(mp4_muxer->subtitle_pkt);

    return 0;
}

int get_system_time()
{
	struct timeval tv;
    struct tm* ptm;
    char time[50];

    gettimeofday(&tv, NULL);
    ptm = localtime (&(tv.tv_sec));
    strftime(time, sizeof(time), "%Y-%m-%d %H:%M:%S", ptm);
    snprintf(time_string, 100, "Dialogue: 0,0:00:00.00,0:00:00.00,Default,,0,0,0,,%s", time);
    //printf("%s\n", time_string);
    return 0;
}
#endif

int open_mp4_muxer(mp4_muxer* mp4_muxer)
{
    int ret = 0;
    avformat_alloc_output_context2(&mp4_muxer->fmt_ctx, NULL, "mp4", filepath);
    if (!mp4_muxer->fmt_ctx) {
        printf("alloc output context failed.\n");
        return -1;
    }
    // create video stream and open video codec
    mp4_muxer->video_stream = avformat_new_stream(mp4_muxer->fmt_ctx, NULL);
    if (!mp4_muxer->video_stream) {
        printf("new video stream failed.\n");
        return -1;
    }
    mp4_muxer->video_stream->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
    mp4_muxer->video_stream->codecpar->codec_id   = AV_CODEC_ID_MJPEG;
    mp4_muxer->video_stream->codecpar->format     = AV_PIX_FMT_YUVJ420P;
    mp4_muxer->video_stream->codecpar->width      = VIDEO_WIDTH;
    mp4_muxer->video_stream->codecpar->height     = VIDEO_HEIGHT;
    mp4_muxer->video_stream->time_base            = (AVRational){1, VIDEO_TIMEBASE};
    // create audio stream and open audio codec
    mp4_muxer->audio_stream = avformat_new_stream(mp4_muxer->fmt_ctx, NULL);
    if (!mp4_muxer->audio_stream) {
        printf("new audio stream failed.\n");
        return -1;
    }
    mp4_muxer->audio_codec = avcodec_find_encoder(AV_CODEC_ID_FLAC);
    mp4_muxer->audio_codec_ctx = avcodec_alloc_context3(mp4_muxer->audio_codec);
    if (!mp4_muxer->audio_codec_ctx) {
        printf("new audio_codec_ctx failed.\n");
        return -1;
    }
    mp4_muxer->audio_codec_ctx->sample_rate = AUDIO_SAMPLERATE;
    mp4_muxer->audio_codec_ctx->channel_layout = AV_CH_LAYOUT_STEREO;
    mp4_muxer->audio_codec_ctx->channels = av_get_channel_layout_nb_channels(AV_CH_LAYOUT_STEREO);
    mp4_muxer->audio_codec_ctx->sample_fmt = mp4_muxer->audio_codec->sample_fmts[0];
    mp4_muxer->audio_codec_ctx->time_base = (AVRational){1, AUDIO_SAMPLERATE};
    mp4_muxer->audio_codec_ctx->frame_size = FLAC_MAX_BLOCKSIZE;
    if (avcodec_open2(mp4_muxer->audio_codec_ctx, mp4_muxer->audio_codec, NULL) < 0) {
        printf("open audio codec failed.\n");
        return -1;
    }
    avcodec_parameters_from_context(mp4_muxer->audio_stream->codecpar, mp4_muxer->audio_codec_ctx);
    // audio frame initialize
    mp4_muxer->audio_frame = av_frame_alloc();
    if (!mp4_muxer->audio_frame) {
        printf("malloc audio frame failed.\n");
        return -1;
    }
    mp4_muxer->audio_frame->nb_samples = AUDIO_FRAME_SIZE;
    mp4_muxer->audio_frame->format = mp4_muxer->audio_codec_ctx->sample_fmt;
    mp4_muxer->audio_frame->channel_layout = mp4_muxer->audio_codec_ctx->channel_layout;
    mp4_muxer->audio_frame->pts = 0;
    av_frame_get_buffer(mp4_muxer->audio_frame, 0);
    if (!mp4_muxer->audio_frame) {
        printf("get audio frame buffer failed.\n");
        return -1;
    }
#ifdef  ENCODE_SUBTITLE
    // create subtitle stream and open subtitle codec
    mp4_muxer->subtitle_stream = avformat_new_stream(mp4_muxer->fmt_ctx, NULL);
    if (!mp4_muxer->subtitle_stream) {
        printf("new subtitle_stream failed.\n");
        return -1;
    }
    mp4_muxer->subtitle_codec = avcodec_find_encoder(AV_CODEC_ID_MOV_TEXT); 
    mp4_muxer->subtitle_codec_ctx = avcodec_alloc_context3(mp4_muxer->subtitle_codec);
    if (!mp4_muxer->subtitle_codec_ctx) {
        printf("new subtitle_codec_ctx failed.\n");
        return -1;
    }
    mp4_muxer->subtitle_codec_ctx->codec_id = AV_CODEC_ID_MOV_TEXT;
    mp4_muxer->subtitle_codec_ctx->codec_type = AVMEDIA_TYPE_SUBTITLE;
    mp4_muxer->subtitle_stream->time_base = (AVRational){1, VIDEO_TIMEBASE};
    mp4_muxer->subtitle_codec_ctx->time_base = mp4_muxer->subtitle_stream->time_base;
    mp4_muxer->subtitle_codec_ctx->subtitle_header = av_asprintf(
            "[Script Info]\r\n"
            "; Script generated by FFmpeg/Lavc%s\r\n"
            "ScriptType: v4.00+\r\n"
            "PlayResX: 1920\r\n"
            "PlayResY: 1080\r\n"
            "ScaledBorderAndShadow: yes\r\n"
            "\r\n"
            "[V4+ Styles]\r\n"

            /* ASSv4 header */
            "Format: Name, "
            "Fontname, Fontsize, "
            "PrimaryColour, SecondaryColour, OutlineColour, BackColour, "
            "Bold, Italic, Underline, StrikeOut, "
            "ScaleX, ScaleY, "
            "Spacing, Angle, "
            "BorderStyle, Outline, Shadow, "
            "Alignment, MarginL, MarginR, MarginV, "
            "Encoding\r\n"

            "Style: "
            "Default,"             /* Name */
            "Arial,10,"               /* Font{name,size} */
            "&H0xffffff,&H0xffffff,&H0,&H0," /* {Primary,Secondary,Outline,Back}Colour */
            "0,0,0,0,"          /* Bold, Italic, Underline, StrikeOut */
            "100,100,"             /* Scale{X,Y} */
            "0,0,"                 /* Spacing, Angle */
            "1,1,0,"              /* BorderStyle, Outline, Shadow */
            "1,0,0,0,"            /* Alignment, Margin[LRV] */
            "0\r\n"                /* Encoding */

            "\r\n"
            "[Events]\r\n"
            "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\r\n",
            !(mp4_muxer->subtitle_codec_ctx->flags & AV_CODEC_FLAG_BITEXACT) ? AV_STRINGIFY(LIBAVCODEC_VERSION) : "");
    mp4_muxer->subtitle_codec_ctx->subtitle_header_size = strlen(mp4_muxer->subtitle_codec_ctx->subtitle_header);
    if (avcodec_open2(mp4_muxer->subtitle_codec_ctx, mp4_muxer->subtitle_codec, NULL) < 0)
        printf("open subtitle codec failed.\n");
    avcodec_parameters_from_context(mp4_muxer->subtitle_stream->codecpar, mp4_muxer->subtitle_codec_ctx);
    mp4_muxer->subtitle = (AVSubtitle*)av_mallocz(sizeof(AVSubtitle));
    mp4_muxer->subtitle->format = 1;
    mp4_muxer->subtitle->num_rects = 1;
    mp4_muxer->subtitle->rects = (AVSubtitleRect**)av_mallocz(sizeof(AVSubtitleRect*));
    mp4_muxer->subtitle->rects[0] = (AVSubtitleRect*)av_mallocz(sizeof(AVSubtitleRect));
    mp4_muxer->subtitle->rects[0]->type = SUBTITLE_ASS;
    mp4_muxer->subtitle->rects[0]->ass = time_string;
    mp4_muxer->subtitle->start_display_time = 0;
    mp4_muxer->subtitle_pkt = av_packet_alloc();
    if (!mp4_muxer->subtitle_pkt) {
        printf("malloc subtitle pkt failed.\n");
        return -1;
    }
#endif
    // set compliance experimental flag, in order to support flac can be packaged into mp4
    mp4_muxer->fmt_ctx->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL;
    if (!(mp4_muxer->fmt_ctx->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&mp4_muxer->fmt_ctx->pb, filepath, AVIO_FLAG_WRITE) < 0) {
            printf("Could not open output file, %s\n", filepath);
            return -1;
        }
    }
    if (avformat_write_header(mp4_muxer->fmt_ctx, NULL) < 0) {
        printf("Error writing file header\n");
        return -1;
    }
    // get pkt
    mp4_muxer->audio_pkt = av_packet_alloc();
    if (!mp4_muxer->audio_pkt) {
        printf("malloc audio pkt failed.\n");
        return -1;
    }
    mp4_muxer->video_pkt = av_packet_alloc();
    if (!mp4_muxer->video_pkt) {
        printf("malloc video pkt failed.\n");
        return -1;
    }
    return 0;
}

int close_mp4_muxer(mp4_muxer* mp4_muxer)
{
    if (mp4_muxer->fmt_ctx->pb)
        av_write_trailer(mp4_muxer->fmt_ctx);
    if (mp4_muxer->audio_codec_ctx)
        avcodec_free_context(&mp4_muxer->audio_codec_ctx);
    if (mp4_muxer->audio_pkt)
        av_packet_free(&mp4_muxer->audio_pkt);
    if (mp4_muxer->video_pkt)
        av_packet_free(&mp4_muxer->video_pkt);
    if (mp4_muxer->audio_frame)
        av_frame_free(&mp4_muxer->audio_frame);
#ifdef  ENCODE_SUBTITLE
    if (mp4_muxer->subtitle_codec_ctx)
        avcodec_free_context(&mp4_muxer->subtitle_codec_ctx);
    if (mp4_muxer->subtitle_pkt)
        av_packet_free(&mp4_muxer->subtitle_pkt);
    if (mp4_muxer->subtitle && mp4_muxer->subtitle->rects && mp4_muxer->subtitle->rects[0])
        av_freep(mp4_muxer->subtitle->rects);
    if (mp4_muxer->subtitle && mp4_muxer->subtitle->rects)
        av_freep(&mp4_muxer->subtitle->rects);
    if (mp4_muxer->subtitle)
        av_freep(&mp4_muxer->subtitle);
#endif
    if (mp4_muxer->fmt_ctx)
        avformat_free_context(mp4_muxer->fmt_ctx);
    last_pts_flag = 0;
    audio_mute_flag = 0;
    audio_head = 0;
    video_head = 0;
    audio_pts  = 0;
    video_pts  = 0;
    video_pkt_pts = 0;
    return 0;
}

int open_hdmi_rx_device()
{
    int ret = 0;
    if (rx_fd < 0) {
        rx_fd = open("/dev/hdmi_rx" , O_RDWR);
        if (rx_fd < 0) {
            return -1;
        }
    }
    ioctl(rx_fd, HDMI_RX_SET_VIDEO_DATA_PATH, HDMI_RX_VIDEO_TO_DE_AND_KSHM); 
    ioctl(rx_fd, HDMI_RX_SET_AUDIO_DATA_PATH, HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_BYPASS_TO_HDMI_TX);
    ioctl(rx_fd, HDMI_RX_SET_VIDEO_STOP_MODE, stop_mode);
    ioctl(rx_fd, HDMI_RX_SET_VIDEO_ENC_QUALITY , JPEG_ENC_QUALITY_TYPE_NORMAL);
    ioctl(rx_fd, HDMI_RX_SET_DISPLAY_INFO, &dis_info);
    ioctl(rx_fd, HDMI_RX_SET_PBP_MODE, g_pbp_mode);
    hdmi_rx_set_enc_table();

    vkshm_fd = open("/dev/kshmdev", O_RDONLY);
    ret = ioctl(rx_fd, HDMI_RX_VIDEO_KSHM_ACCESS, &video_read_hdl);
    if (ret < 0) {
        printf("get video kshm handle failed.\n");
        return ret;
    }
    ioctl(vkshm_fd , KSHM_HDL_SET , &video_read_hdl);

    akshm_fd = open("/dev/kshmdev", O_RDONLY);
    ret = ioctl(rx_fd, HDMI_RX_AUDIO_KSHM_ACCESS, &audio_read_hdl);
    if (ret < 0) {
        printf("get audio kshm handle failed.\n");
        return ret;
    }
    ioctl(akshm_fd , KSHM_HDL_SET , &audio_read_hdl);
    ioctl(rx_fd, HDMI_RX_START);
    return ret;
}

int close_hdmi_rx_device()
{
    if (rx_fd >= 0) {
        ioctl(rx_fd, HDMI_RX_STOP);
        close(rx_fd);
        rx_fd = -1;
    }
    if (vkshm_fd >= 0) {
        close(vkshm_fd);
        vkshm_fd = -1;
    }
    if (akshm_fd >= 0) {
        close(akshm_fd);
        akshm_fd = -1;
    }
    return 0;
}

int hdmi_rx_set_enc_table()
{
    struct jpeg_enc_quant enc_table;

    if (rx_fd >= 0) {
        memcpy(&enc_table.dec_quant_y , dec_0 , 64);
        memcpy(&enc_table.dec_quant_c , dec_0 , 64);
        memcpy(&enc_table.enc_quant_y , enc_0 , 128);
        memcpy(&enc_table.enc_quant_c , enc_0 , 128);

        ioctl(rx_fd , HDMI_RX_SET_ENC_QUANT , &enc_table);
        return 0;
    } else {
        return -1;
    }
}
