#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <ctype.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#include <hcuapi/common.h>
#include <hcuapi/auddec.h>
#include <hcuapi/codec_id.h>

#include <kernel/lib/console.h>

#include <aac/aacdecoder_lib.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

#define MAX_EXTRADATA_SIZE     (16)
#define MAX_INPUT_BUFFER_SIZE  (1024)
#define MAX_OUTPUT_BUFFER_SIZE (4096)

// Structure to manage audio playback state
typedef struct {
	FILE *file;
	int fd;
	void *data;
	uint8_t *extradata_buf;
	TaskHandle_t task_handle;
	SemaphoreHandle_t mutex;
	volatile int stop_flag;
} auddec_play_ctx_t;

static auddec_play_ctx_t g_play_ctx = {0};

static int hex_string_to_bytes(const char *hex_str, unsigned char *output, size_t max_len) {
    const char* pos = hex_str;
    size_t len = 0;
    int has_prefix = 0;
 
    // 跳过0x前缀
    if (strlen(hex_str) >= 2 && hex_str[0] == '0' && tolower(hex_str[1]) == 'x') {
        pos += 2;
        has_prefix = 1;
    }
 
    // 处理逗号分隔格式
    char copy[max_len * 3];  // 每个字节最多3字符（0xXX）
    char* dst = copy;
    for (const char* p = pos; *p && len < max_len * 2 - 1; p++) {
        if (!isxdigit(*p) && *p != ',') continue;
        if (*p == ',') {
            *dst++ = ' ';
            continue;
        }
        *dst++ = tolower(*p);
    }
    *dst = '\0';
 
    // 实际解析
    pos = copy;
    while (*pos && len < max_len) {
        // 跳过空白字符
        while (isspace(*pos)) pos++;
        
        // 解析单个字节
        char byte_str[3] = {0};
        strncpy(byte_str, pos, 2);
        output[len++] = (unsigned char)strtol(byte_str, NULL, 16);
        
        pos += 2;
    }
 
    return len;
}

static int auddec_aac_play(int argc , char *argv[])
{
	FILE *file;
	int ret;
	int fd;
	struct audio_config acfg = {0};
	AvPktHd pkthd = {0};
	void *data;
	int size;

	if (argc < 2) {
		return -1;
	}

	file = fopen(argv[1], "rb");
	if (!file) {
		return -1;
	}

	fd = open("/dev/auddec", O_RDWR);
	if (fd < 0) {
		fclose(file);
		return -1;
	}

	acfg.codec_id = HC_AVCODEC_ID_AAC;
	if (argc > 2) {
		acfg.extradata_size = hex_string_to_bytes(argv[2], acfg.extra_data, MAX_EXTRADATA_SIZE);
	}
	ret = ioctl(fd, AUDDEC_INIT, &acfg);
	if (ret < 0) {
		close(fd);
		fclose(file);
	}
	ioctl(fd, AUDDEC_START, 0);

	data = malloc(16 * 1024);
	if (!data) {
		close(fd);
		fclose(file);
		return -1;
	}

	do {
		ret = fread(&size, 1, 4, file);
		if (ret != 4) {
			break;
		}

		if (size > 16 * 1024) {
			break;
		}
		pkthd.size = size;

		while (write(fd, &pkthd, sizeof(AvPktHd)) != sizeof(AvPktHd)) {
			usleep(20 * 1000);
		}

		ret = fread(data, 1, pkthd.size, file);
		if (ret != pkthd.size) {
			memset(data, 0, pkthd.size);
		}

		while (write(fd, data, pkthd.size) != pkthd.size) {
			usleep(20 * 1000);
		}

		if (ret != pkthd.size) {
			break;
		}
	} while (ret > 0);

	pkthd.flag = AV_PACKET_EOS;
	while (write(fd, &pkthd, sizeof(AvPktHd)) != sizeof(AvPktHd)) {
		usleep(20 * 1000);
	}

	do {
		int eos;
		ioctl(fd, AUDDEC_CHECK_EOS, &eos);
		if (eos) {
			break;
		}
		usleep(5 * 1000);
	} while (1);

	free(data);
	close(fd);
	fclose(file);
	return 0;
}

/******************* use auddec to decode aac & render **********************/
CONSOLE_CMD(auddec_aac_play, "NULL", auddec_aac_play, CONSOLE_CMD_MODE_SELF, "auddec_play file_path");

// Read 32-bit little endian value from file
static inline int read_uint32_le(FILE *f, uint32_t *value)
{
	uint8_t buf[4];
	if (fread(buf, 1, 4, f) != 4) {
		return -1;
	}
	*value = buf[0] | (buf[1] << 8) | (buf[2] << 16) | (buf[3] << 24);
	return 0;
}

// Thread function to play audio
static void auddec_play_task(void *pvParameters)
{
	auddec_play_ctx_t *ctx = (auddec_play_ctx_t *)pvParameters;
	struct audio_config acfg = {0};
	AvPktHd pkthd = {0};
	uint32_t frame_size;
	uint32_t codec_id = 0;
	uint32_t sample_rate = 0;
	uint32_t channels = 0;
	uint32_t extradata_size = 0;
	int ret;

	if (!ctx || !ctx->file || !ctx->mutex) {
		goto cleanup;
	}

	// Take mutex to indicate playback is active
	// This will block if auddec_stop is trying to stop
	if (xSemaphoreTake(ctx->mutex, portMAX_DELAY) != pdTRUE) {
		goto cleanup;
	}

	// Read file header: codec_id, sample_rate, channels, extradata_size (all 32-bit little endian)
	if (read_uint32_le(ctx->file, &codec_id) < 0) {
		goto cleanup;
	}
	if (read_uint32_le(ctx->file, &sample_rate) < 0) {
		goto cleanup;
	}
	if (read_uint32_le(ctx->file, &channels) < 0) {
		goto cleanup;
	}
	if (read_uint32_le(ctx->file, &extradata_size) < 0) {
		goto cleanup;
	}

	// Read extradata if size is not 0
	if (extradata_size > 0) {
		ctx->extradata_buf = malloc(extradata_size);
		if (!ctx->extradata_buf) {
			goto cleanup;
		}
		if (fread(ctx->extradata_buf, 1, extradata_size, ctx->file) != extradata_size) {
			goto cleanup;
		}
	}

	ctx->fd = open("/dev/auddec", O_RDWR);
	if (ctx->fd < 0) {
		goto cleanup;
	}

	// Setup audio_config from file header
	acfg.codec_id = codec_id;
	acfg.channels = channels;
	acfg.sample_rate = sample_rate;
	acfg.extradata_size = extradata_size;

	// Set extradata based on size
	if (extradata_size > 0) {
		if (extradata_size > 512) {
			// Use extradata pointer mode
			acfg.extradata_mode = 1;
			acfg.extradata = ctx->extradata_buf;
		} else {
			// Use extra_data array mode
			acfg.extradata_mode = 0;
			memcpy(acfg.extra_data, ctx->extradata_buf, extradata_size);
		}
	}

	ret = ioctl(ctx->fd, AUDDEC_INIT, &acfg);
	if (ret < 0) {
		goto cleanup;
	}
	ioctl(ctx->fd, AUDDEC_START, 0);

	ctx->data = malloc(16 * 1024);
	if (!ctx->data) {
		goto cleanup;
	}

	// Read and play audio frames
	// Each frame: frame_size (4 bytes, 32-bit little endian) + frame_data
	do {
		// Check stop flag
		if (ctx->stop_flag) {
			break;
		}

		ret = read_uint32_le(ctx->file, &frame_size);
		if (ret < 0) {
			break;
		}

		if (frame_size > 16 * 1024) {
			break;
		}
		pkthd.size = frame_size;

		while (write(ctx->fd, &pkthd, sizeof(AvPktHd)) != sizeof(AvPktHd)) {
			if (ctx->stop_flag) {
				goto cleanup;
			}
			usleep(20 * 1000);
		}

		ret = fread(ctx->data, 1, pkthd.size, ctx->file);
		if (ret != pkthd.size) {
			memset(ctx->data, 0, pkthd.size);
		}

		while (write(ctx->fd, ctx->data, pkthd.size) != pkthd.size) {
			if (ctx->stop_flag) {
				goto cleanup;
			}
			usleep(20 * 1000);
		}

		if (ret != pkthd.size) {
			break;
		}
	} while (ret > 0 && !ctx->stop_flag);

	// Send EOS if not stopped
	if (!ctx->stop_flag) {
		pkthd.flag = AV_PACKET_EOS;
		while (write(ctx->fd, &pkthd, sizeof(AvPktHd)) != sizeof(AvPktHd)) {
			if (ctx->stop_flag) {
				break;
			}
			usleep(20 * 1000);
		}

		do {
			int eos;
			ioctl(ctx->fd, AUDDEC_CHECK_EOS, &eos);
			if (eos || ctx->stop_flag) {
				break;
			}
			usleep(5 * 1000);
		} while (1);
	}

cleanup:
	// Cleanup resources
	if (ctx->data) {
		free(ctx->data);
		ctx->data = NULL;
	}
	if (ctx->extradata_buf) {
		free(ctx->extradata_buf);
		ctx->extradata_buf = NULL;
	}
	if (ctx->fd >= 0) {
		close(ctx->fd);
		ctx->fd = -1;
	}
	if (ctx->file) {
		fclose(ctx->file);
		ctx->file = NULL;
	}
	if (ctx->mutex) {
		xSemaphoreGive(ctx->mutex);
	}
	ctx->task_handle = NULL;
	ctx->stop_flag = 0;

	vTaskDelete(NULL);
}

static int auddec_play(int argc, char *argv[])
{
	SemaphoreHandle_t mutex;

	if (argc < 2) {
		return -1;
	}

	// Check if already playing - if so, stop it first
	if (g_play_ctx.task_handle != NULL) {
		printf("Audio playback is already running. Stopping current playback...\n");
		
		// Save mutex reference before stopping
		mutex = g_play_ctx.mutex;
		
		// Set stop flag to signal task to stop
		if (g_play_ctx.mutex) {
			g_play_ctx.stop_flag = 1;
			
			// Wait for task to finish and release mutex (with timeout)
			if (xSemaphoreTake(g_play_ctx.mutex, pdMS_TO_TICKS(5000)) == pdTRUE) {
				// Task has finished and released mutex
				xSemaphoreGive(g_play_ctx.mutex);
				
				// Wait a bit more to ensure task_handle is cleared
				int timeout = 10;
				while (g_play_ctx.task_handle && timeout > 0) {
					vTaskDelay(pdMS_TO_TICKS(10));
					timeout--;
				}
				
				printf("Previous audio playback stopped.\n");
			} else {
				// Timeout - try to continue anyway
				printf("Warning: Previous playback did not stop within timeout, continuing anyway.\n");
			}
		} else {
			// No mutex, just wait for task_handle to clear
			int timeout = 50;
			g_play_ctx.stop_flag = 1;
			while (g_play_ctx.task_handle && timeout > 0) {
				vTaskDelay(pdMS_TO_TICKS(100));
				timeout--;
			}
			if (g_play_ctx.task_handle) {
				printf("Warning: Previous playback task still running, but continuing with new playback.\n");
			}
		}
		
		// Clean up any remaining resources
		if (g_play_ctx.file) {
			fclose(g_play_ctx.file);
			g_play_ctx.file = NULL;
		}
		if (g_play_ctx.fd >= 0) {
			close(g_play_ctx.fd);
			g_play_ctx.fd = -1;
		}
		if (g_play_ctx.data) {
			free(g_play_ctx.data);
			g_play_ctx.data = NULL;
		}
		if (g_play_ctx.extradata_buf) {
			free(g_play_ctx.extradata_buf);
			g_play_ctx.extradata_buf = NULL;
		}
		g_play_ctx.task_handle = NULL;
		g_play_ctx.stop_flag = 0;
		// mutex is already saved in 'mutex' variable above
	} else {
		// No existing playback, mutex will be created below
		mutex = NULL;
	}

	// Create mutex if not exists
	if (!mutex) {
		mutex = xSemaphoreCreateMutex();
		if (!mutex) {
			return -1;
		}
	}

	// Initialize context (preserve mutex)
	memset(&g_play_ctx, 0, sizeof(auddec_play_ctx_t));
	g_play_ctx.mutex = mutex;

	// Open file
	g_play_ctx.file = fopen(argv[1], "rb");
	if (!g_play_ctx.file) {
		return -1;
	}

	g_play_ctx.fd = -1;
	g_play_ctx.stop_flag = 0;

	// Create task to play audio
	if (xTaskCreate(auddec_play_task, "auddec_play", 4096, &g_play_ctx, 5, &g_play_ctx.task_handle) != pdPASS) {
		fclose(g_play_ctx.file);
		g_play_ctx.file = NULL;
		return -1;
	}

	printf("Audio playback started. Use 'auddec_stop' to stop.\n");
	return 0;
}

static int auddec_stop(int argc, char *argv[])
{
	// Check if task is running
	if (!g_play_ctx.task_handle) {
		printf("No audio playback is running.\n");
		return -1;
	}

	// Check if mutex exists
	if (!g_play_ctx.mutex) {
		printf("No audio playback is running.\n");
		return -1;
	}

	// Set stop flag to signal task to stop
	g_play_ctx.stop_flag = 1;

	// Wait for task to finish and release mutex (with timeout)
	// Task will release mutex when it finishes cleanup
	if (xSemaphoreTake(g_play_ctx.mutex, pdMS_TO_TICKS(5000)) == pdTRUE) {
		// Task has finished and released mutex
		xSemaphoreGive(g_play_ctx.mutex);
		
		// Wait a bit more to ensure task_handle is cleared
		int timeout = 10;
		while (g_play_ctx.task_handle && timeout > 0) {
			vTaskDelay(pdMS_TO_TICKS(10));
			timeout--;
		}
		
		printf("Audio playback stopped.\n");
		return 0;
	}

	// Timeout - task didn't finish in time
	// Check if task_handle is still valid
	if (g_play_ctx.task_handle) {
		printf("Warning: Task did not exit within timeout.\n");
	} else {
		printf("Audio playback stopped.\n");
	}
	return 0;
}

/******************* use auddec to decode audio from custom format file & render **********************/
CONSOLE_CMD(auddec_play, "NULL", auddec_play, CONSOLE_CMD_MODE_SELF, "example: auddec_play file_path");
CONSOLE_CMD(auddec_stop, "NULL", auddec_stop, CONSOLE_CMD_MODE_SELF, "auddec_stop - stop audio playback");




static int open_auddec(enum HCAVCodecID codec_id, int channels, int sample_rate, int bitdepth)
{
	int fd, ret;
	struct audio_config acfg = {0};

	fd = open("/dev/auddec", O_RDWR);
	if (fd < 0) {
		return fd;
	}

	acfg.channels = channels;
	acfg.sample_rate = sample_rate;
	acfg.bits_per_coded_sample = bitdepth;
	acfg.codec_id = codec_id;
	ret = ioctl(fd, AUDDEC_INIT, &acfg);
	if (ret < 0) {
		close(fd);
		return ret;
	}
	ret = ioctl(fd, AUDDEC_START, 0);
	if (ret < 0) {
		close(fd);
		return ret;
	}

	return fd;
}

static HANDLE_AACDECODER open_aacdec(void *extradata, int extradata_size)
{
	HANDLE_AACDECODER handle;
	int err;

	handle = aacDecoder_Open(extradata_size ? TT_MP4_RAW : TT_MP4_ADTS, 1);
	if (!handle) {
		return NULL;
	}

	if (extradata_size) {
		if ((err = aacDecoder_ConfigRaw(handle, (UCHAR **)&extradata, (const UINT *)&extradata_size)) != AAC_DEC_OK) {
			uint8_t *a = extradata;
			printf("config extradata err:\n");
			for(int i = 0; i < extradata_size; i++) {
				printf("0x%.2x ", a[i]);
			}
			printf("\n");
			aacDecoder_Close(handle);
			return NULL;
		}
	}

	if (aacDecoder_SetParam(handle, AAC_PCM_MAX_OUTPUT_CHANNELS, 2) != AAC_DEC_OK) {
		printf("set downmix err\n");
		aacDecoder_Close(handle);
		return NULL;
	}

	return handle;
}

static int fdk_aac_play(int argc, char *argv[])
{
	FILE *file = NULL;
	int ret = 0;
	int auddec = -1;
	AvPktHd pkthd = {0};
	void *read_buf = NULL;
	void *dec_buf = NULL;
	int size, valid;
	HANDLE_AACDECODER aacdec = NULL;
	CStreamInfo *stream_info;
	unsigned char extradata[MAX_EXTRADATA_SIZE];
	int extradata_size = 0;

	if (argc < 2) {
		return -1;
	}

	file = fopen(argv[1], "rb");
	if (!file) {
		return -1;
	}

	if (argc > 2) {
		extradata_size = hex_string_to_bytes(argv[2], extradata, MAX_EXTRADATA_SIZE);
	}

	read_buf = malloc(MAX_INPUT_BUFFER_SIZE);
	if (!read_buf) {
		ret = -1;
		goto end;
	}

	dec_buf = malloc(MAX_OUTPUT_BUFFER_SIZE);
	if (!dec_buf) {
		ret = -1;
		goto end;
	}

	aacdec = open_aacdec(extradata, extradata_size);
	if (!aacdec) {
		ret = -1;
		goto end;
	}

	do {
		ret = fread(&size, 1, 4, file);
		if (ret != 4) {
			break;
		}

		if (size > MAX_INPUT_BUFFER_SIZE) {
			break;
		}

		ret = fread(read_buf, 1, size, file);
		if (ret != size) {
			break;
		}

		valid = size;
		//printf("size %d\n", size);
		ret = aacDecoder_Fill(aacdec, (UCHAR **)&read_buf, (const UINT *)&size, &valid);
		if (AAC_DEC_OK != ret) {
			continue;
		}
		//printf("valid %d\n", valid);
		ret = aacDecoder_DecodeFrame(aacdec, dec_buf, MAX_OUTPUT_BUFFER_SIZE / 2, 0);
		if (AAC_DEC_OK != ret) {
			continue;
		}

		stream_info = aacDecoder_GetStreamInfo(aacdec);
		if (stream_info == NULL || stream_info->sampleRate <= 0 ||
			stream_info->frameSize <= 0 || stream_info->numChannels <= 0) {
			if (stream_info) {
				printf("ch %d, rate %d, fs %d\n",
					stream_info->numChannels, stream_info->sampleRate, stream_info->frameSize);
			}
			continue;
		}

		if (auddec < 0) {
			printf("ch %d, rate %d, fs %d\n",
					stream_info->numChannels, stream_info->sampleRate, stream_info->frameSize);
			auddec = open_auddec(HC_AVCODEC_ID_PCM_S16LE,
				stream_info->numChannels, stream_info->sampleRate, 16);
			if (auddec < 0) {
				ret = -1;
				goto end;
			}
		}

		pkthd.size = stream_info->numChannels * stream_info->frameSize * 2;
		while (write(auddec, &pkthd, sizeof(AvPktHd)) != sizeof(AvPktHd)) {
			usleep(20 * 1000);
		}
		while (write(auddec, dec_buf, pkthd.size) != pkthd.size) {
			usleep(20 * 1000);
		}
	} while (1);

	if (auddec > 0) {
		pkthd.flag = AV_PACKET_EOS;
		while (write(auddec, &pkthd, sizeof(AvPktHd)) != sizeof(AvPktHd)) {
			usleep(20 * 1000);
		}

		do {
			int eos;
			ioctl(auddec, AUDDEC_CHECK_EOS, &eos);
			if (eos) {
				break;
			}
			usleep(5 * 1000);
		} while (1);
	}

end:
	if (read_buf)
		free(read_buf);
	if (dec_buf)
		free(dec_buf);
	if (auddec > 0)
		close(auddec);
	if (file)
		fclose(file);
	if (aacdec)
		aacDecoder_Close(aacdec);

	return ret;
}

/******************* use fdk aac dec to decode aac, auddec to render **********************/
CONSOLE_CMD(fdk_aac_play, "NULL", fdk_aac_play, CONSOLE_CMD_MODE_SELF, "fdk_aac_play file_path 0x12,0x10");
//fdk_aac_play /media/sda1/miracast.aac
//fdk_aac_play /media/sda1/carplay.aac 12,10
//fdk_aac_play /media/sda1/aircast.aac f8,e8,50,00

