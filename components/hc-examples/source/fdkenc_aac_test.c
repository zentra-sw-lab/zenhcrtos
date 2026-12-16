#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <pthread.h>
#include <dirent.h>
#include <sys/stat.h>

#ifdef __linux__
#include <sys/msg.h>
#include <termios.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include "console.h"
#else
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <kernel/lib/console.h>
#include "showlogo.h"
#endif

#include <hcuapi/avsync.h>
#include <hcuapi/snd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <hcuapi/common.h>
#include <hcuapi/auddec.h>
#include <hcuapi/snd.h>

#include <fdk-aac/aacenc_lib.h>

typedef struct {
    char chunk_id[4];        // "RIFF"
    uint32_t chunk_size;     // 文件总大小 - 8
    char format[4];          // "WAVE"
    
    char subchunk1_id[4];    // "fmt "
    uint32_t subchunk1_size; // PCM格式块大小 (16)
    uint16_t audio_format;   // 音频格式 (1=PCM)
    uint16_t num_channels;   // 声道数
    uint32_t sample_rate;    // 采样率
    uint32_t byte_rate;      // 每秒字节数
    uint16_t block_align;    // 每个样本的字节数
    uint16_t bits_per_sample;// 位深度
    
    char subchunk2_id[4];    // "data"
    uint32_t subchunk2_size; // 数据大小
} WavHeader;


// 错误代码
#define ERR_SUCCESS 0
#define ERR_OPEN_INPUT_FILE -1
#define ERR_OPEN_OUTPUT_FILE -2
#define ERR_INVALID_WAV_FILE -3
#define ERR_ENCODER_OPEN -4
#define ERR_SET_PARAM -5
#define ERR_ENCODER_INIT -6
#define ERR_GET_ENCODER_INFO -7
#define ERR_MEMORY_ALLOCATION -8
#define ERR_ENCODING -9
static pthread_t aac_enc_thread_id = 0;
static char aac_wav_filename[128];
static char aac_out_filename[128];
static int vbr_mode = 1;
static int g_stop_aac_enc = 0;
// 打印使用说明
void print_usage(const char* program_name) {
    printf("Usage: %s <input.wav> <output.aac> <vbr_mode>\n", program_name);
    printf("  vbr_mode: 1-5 (1=lowest quality, 5=highest quality)\n");
    printf("Example: %s input.wav output.aac 4\n", program_name);
}

// 验证WAV文件头
int validate_wav_header(WavHeader* header) {
    // 检查RIFF和WAVE标记
    if (memcmp(header->chunk_id, "RIFF", 4) != 0 ||
        memcmp(header->format, "WAVE", 4) != 0) {
        return 0;
    }
    
    // 检查fmt块
    if (memcmp(header->subchunk1_id, "fmt ", 4) != 0) {
        return 0;
    }
    
    // 检查音频格式（只支持PCM）
    if (header->audio_format != 1) {
        return 0;
    }
    
    // 检查位深度（只支持16位）
    if (header->bits_per_sample != 16) {
        return 0;
    }
    
    return 1;
}

// 编码函数
int encode_wav_to_aac_vbr(const char* input_wav_path, const char* output_aac_path, int vbr_mode) {
    HANDLE_AACENCODER h_encoder = NULL;
    AACENC_InfoStruct enc_info = {0};
    INT_PCM* pcm_buffer = NULL;
    UCHAR* aac_buffer = NULL;
    FILE* fp_in = NULL;
    FILE* fp_out = NULL;
    int ret = ERR_SUCCESS;
    int pcm_frame_size = 0;
    int aac_buffer_size = 0;
    
    WavHeader wav_header;
    int sample_rate = 0;
    int num_channels = 0;
    long pcm_data_start = 0;
    long pcm_data_size = 0;
    
    // 验证VBR模式
    if (vbr_mode < 1 || vbr_mode > 5) {
        fprintf(stderr, "Error: Invalid VBR mode (%d). Must be between 1 and 5.\n", vbr_mode);
        return ERR_SET_PARAM;
    }
    
    // 1. 打开输入WAV文件
    fp_in = fopen(input_wav_path, "rb");
    if (!fp_in) {
        fprintf(stderr, "Error: Could not open input WAV file %s\n", input_wav_path);
        ret = ERR_OPEN_INPUT_FILE;
        goto cleanup;
    }
    
    // 2. 读取WAV文件头
    size_t read_size = fread(&wav_header, 1, sizeof(WavHeader), fp_in);
    if (read_size != sizeof(WavHeader)) {
        fprintf(stderr, "Error: Failed to read WAV header\n");
        ret = ERR_INVALID_WAV_FILE;
        goto cleanup;
    }
    
    // 3. 验证WAV文件头
    if (!validate_wav_header(&wav_header)) {
        fprintf(stderr, "Error: Invalid WAV file format\n");
        fprintf(stderr, "Only 16-bit PCM WAV files are supported\n");
        ret = ERR_INVALID_WAV_FILE;
        goto cleanup;
    }
    
    // 4. 提取音频参数
    sample_rate = wav_header.sample_rate;
    num_channels = wav_header.num_channels;
    pcm_data_start = ftell(fp_in);
    pcm_data_size = wav_header.subchunk2_size;
    
    printf("WAV file info:\n");
    printf("  Sample rate: %d Hz\n", sample_rate);
    printf("  Channels: %d\n", num_channels);
    printf("  Bit depth: %d bits\n", wav_header.bits_per_sample);
    printf("  Data size: %ld bytes\n", pcm_data_size);
    
    // 5. 打开输出AAC文件
    fp_out = fopen(output_aac_path, "wb");
    if (!fp_out) {
        fprintf(stderr, "Error: Could not open output AAC file %s\n", output_aac_path);
        ret = ERR_OPEN_OUTPUT_FILE;
        goto cleanup;
    }

    // 6. 初始化编码器
    if (aacEncOpen(&h_encoder, 0, num_channels) != AACENC_OK) {
        fprintf(stderr, "Error: Failed to open AAC encoder\n");
        ret = ERR_ENCODER_OPEN;
        goto cleanup;
    }

    // 7. 设置编码器参数
    if (aacEncoder_SetParam(h_encoder, AACENC_AOT, AOT_AAC_LC) != AACENC_OK) {
        fprintf(stderr, "Error: Failed to set AOT\n");
        ret = ERR_SET_PARAM;
        goto cleanup;
    }
    
    if (aacEncoder_SetParam(h_encoder, AACENC_SAMPLERATE, sample_rate) != AACENC_OK) {
        fprintf(stderr, "Error: Failed to set sample rate\n");
        ret = ERR_SET_PARAM;
        goto cleanup;
    }
    
    if (aacEncoder_SetParam(h_encoder, AACENC_CHANNELMODE, 
                           (num_channels == 1) ? MODE_1 : 
                           (num_channels == 2) ? MODE_2 :
                           (num_channels == 3) ? MODE_1_2 :
                           (num_channels == 4) ? MODE_1_2_1 :
                           (num_channels == 5) ? MODE_1_2_2 : MODE_1_2_2_1) != AACENC_OK) {
        fprintf(stderr, "Error: Failed to set channel mode\n");
        ret = ERR_SET_PARAM;
        goto cleanup;
    }
    
    if (aacEncoder_SetParam(h_encoder, AACENC_BITRATEMODE, vbr_mode) != AACENC_OK) {
        fprintf(stderr, "Error: Failed to set VBR mode\n");
        ret = ERR_SET_PARAM;
        goto cleanup;
    }
    
    if (aacEncoder_SetParam(h_encoder, AACENC_TRANSMUX, TT_MP4_ADTS) != AACENC_OK) {
        fprintf(stderr, "Error: Failed to set ADTS transmux\n");
        ret = ERR_SET_PARAM;
        goto cleanup;
    }

    // 8. 初始化编码器
    if (aacEncEncode(h_encoder, NULL, NULL, NULL, NULL) != AACENC_OK) {
        fprintf(stderr, "Error: Failed to initialize encoder\n");
        ret = ERR_ENCODER_INIT;
        goto cleanup;
    }

    // 9. 获取编码器信息
    if (aacEncInfo(h_encoder, &enc_info) != AACENC_OK) {
        fprintf(stderr, "Error: Failed to get encoder info\n");
        ret = ERR_GET_ENCODER_INFO;
        goto cleanup;
    }

    // 10. 分配输入PCM和输出AAC缓冲区
    pcm_frame_size = enc_info.frameLength * num_channels;
    pcm_buffer = (INT_PCM*)malloc(pcm_frame_size * sizeof(INT_PCM));
    if (!pcm_buffer) {
        fprintf(stderr, "Error: Failed to allocate PCM buffer\n");
        ret = ERR_MEMORY_ALLOCATION;
        goto cleanup;
    }

    aac_buffer_size = enc_info.maxOutBufBytes;
    aac_buffer = (UCHAR*)malloc(aac_buffer_size);
    if (!aac_buffer) {
        fprintf(stderr, "Error: Failed to allocate AAC buffer\n");
        ret = ERR_MEMORY_ALLOCATION;
        goto cleanup;
    }

    // 11. 编码循环
    size_t read_samples;
    int in_args_num_in_samples;
    int flush_encoder = 0;
    long total_samples_read = 0;
    long total_samples_encoded = 0;
    
    printf("Starting encoding process...\n");
    printf("Frame length: %d samples\n", enc_info.frameLength);
    printf("Input buffer size: %ld bytes\n", pcm_frame_size * sizeof(INT_PCM));
    printf("Output buffer size: %d bytes\n", aac_buffer_size);
    
    while (!g_stop_aac_enc) {
        // 读取PCM数据
        if (!flush_encoder) {
            read_samples = fread(pcm_buffer, sizeof(INT_PCM), pcm_frame_size, fp_in);
            total_samples_read += read_samples;
            in_args_num_in_samples = read_samples;
            
            if ((int)read_samples < pcm_frame_size) {
                if (feof(fp_in)) {
                    // 文件结束，开始刷新编码器
                    flush_encoder = 1;
                    in_args_num_in_samples = -1; // 指示编码器刷新
                } else {
                    fprintf(stderr, "Error: Failed to read PCM data\n");
                    ret = ERR_ENCODING;
                    goto cleanup;
                }
            }
        } else {
            // 刷新编码器
            in_args_num_in_samples = -1;
        }
        
        // 准备输入缓冲区描述符
        AACENC_BufDesc in_buf = {0};
        void* in_buf_ptr = (flush_encoder && in_args_num_in_samples == -1) ? NULL : pcm_buffer;
        int in_buf_identifier = IN_AUDIO_DATA;
        int in_buf_size = (flush_encoder && in_args_num_in_samples == -1) ? 0 : pcm_frame_size * sizeof(INT_PCM);
        int in_buf_el_size = sizeof(INT_PCM);
        
        in_buf.numBufs = 1;
        in_buf.bufs = &in_buf_ptr;
        in_buf.bufferIdentifiers = &in_buf_identifier;
        in_buf.bufSizes = &in_buf_size;
        in_buf.bufElSizes = &in_buf_el_size;
        
        // 准备输出缓冲区描述符
        AACENC_BufDesc out_buf = {0};
        void* out_buf_ptr = aac_buffer;
        int out_buf_identifier = OUT_BITSTREAM_DATA;
        int out_buf_size = aac_buffer_size;
        int out_buf_el_size = 1;
        
        out_buf.numBufs = 1;
        out_buf.bufs = &out_buf_ptr;
        out_buf.bufferIdentifiers = &out_buf_identifier;
        out_buf.bufSizes = &out_buf_size;
        out_buf.bufElSizes = &out_buf_el_size;
        
        // 准备输入参数
        AACENC_InArgs in_args = {0};
        in_args.numInSamples = in_args_num_in_samples;
        
        // 准备输出参数
        AACENC_OutArgs out_args = {0};
        
        // 调用编码函数
        AACENC_ERROR enc_ret = aacEncEncode(h_encoder, &in_buf, &out_buf, &in_args, &out_args);
        
        if (enc_ret != AACENC_OK && enc_ret != AACENC_ENCODE_EOF) {
            fprintf(stderr, "Encoding failed with error: %d\n", enc_ret);
            ret = ERR_ENCODING;
            goto cleanup;
        }
        
        // 将编码后的数据写入文件
        if (out_args.numOutBytes > 0) {
            size_t written = fwrite(aac_buffer, 1, out_args.numOutBytes, fp_out);
            total_samples_encoded += out_args.numOutBytes;
            if ((int)written != out_args.numOutBytes) {
                fprintf(stderr, "Error: Failed to write all AAC data to file\n");
                ret = ERR_ENCODING;
                goto cleanup;
            }
        }
        
        // 检查是否完成刷新
        if (flush_encoder && enc_ret == AACENC_ENCODE_EOF) {
            break;
        }
        
        // 检查是否应该开始刷新
        if (!flush_encoder && feof(fp_in)) {
            flush_encoder = 1;
        }
        
        // 显示进度
        if (total_samples_read % (pcm_frame_size * 10) == 0) {
            float progress = (float)total_samples_read * sizeof(INT_PCM) / pcm_data_size * 100.0f;
            printf("Progress: %.1f%%\r", progress);
            fflush(stdout);
        }
    }
    
    printf("\nEncoding completed successfully.\n");
    printf("Total samples read: %ld\n", total_samples_read);
    printf("Total AAC data written: %ld bytes\n", total_samples_encoded);
    printf("Output file: %s\n", output_aac_path);

cleanup:
    // 12. 清理资源
    if (h_encoder) {
        aacEncClose(&h_encoder);
    }
    if (pcm_buffer) {
        free(pcm_buffer);
    }
    if (aac_buffer) {
        free(aac_buffer);
    }
    if (fp_in) {
        fclose(fp_in);
    }
    if (fp_out) {
        fclose(fp_out);
    }
    
    return ret;
}


static void *aac_enc_test_thread(void *arg)
{

	encode_wav_to_aac_vbr(aac_wav_filename, aac_out_filename, vbr_mode);
	printf("aac_enc_test_thread exit\n");
	return NULL;
}

static int fdk_enc_aac_test(int argc, char *argv[])
{
	pthread_attr_t attr;

	if (argc != 4) {
		printf ("fdkaac datafile_path lenfile_path\n");
		return -1;
	}

	strncpy(aac_wav_filename, argv[1], sizeof(aac_wav_filename) - 1);
    aac_wav_filename[sizeof(aac_wav_filename) - 1] = '\0';

	strncpy(aac_out_filename, argv[2], sizeof(aac_out_filename) - 1);
    aac_out_filename[sizeof(aac_out_filename) - 1] = '\0';
	vbr_mode = atoi(argv[3]);

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x4000);
	g_stop_aac_enc = 0;
	if(pthread_create(&aac_enc_thread_id, &attr, aac_enc_test_thread, NULL)) {
		return -1;
	}

	return 0;
}

static int fdk_enc_aac_test_stop(int argc, char *argv[])
{
	(void)argc;
	(void)(**argv);
	g_stop_aac_enc = 1;
	if(aac_enc_thread_id)
		pthread_join(aac_enc_thread_id, NULL);
	aac_enc_thread_id = 0;
	return 0;
}

CONSOLE_CMD(fdk_enc_aac, NULL, fdk_enc_aac_test, CONSOLE_CMD_MODE_SELF,
		"fdk_enc_aac infile outfile vbrmode")
CONSOLE_CMD(fdk_aac_enc_stop, NULL, fdk_enc_aac_test_stop, CONSOLE_CMD_MODE_SELF,
		"fdk_aac_enc_stop")
