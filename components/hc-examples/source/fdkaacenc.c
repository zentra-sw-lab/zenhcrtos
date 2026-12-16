#include <stdio.h>
#include <string.h>
#include <getopt.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <malloc.h>
#include <string.h>
#include <time.h>


#include <kernel/lib/console.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <fdk-aac/aacenc_lib.h>


#define N_SAMPLE_NUM 480 

typedef struct AAC_ELD_Encoder_st {
	HANDLE_AACENCODER handle;
	size_t input_size;
	uint8_t* input_buf;
	int16_t* convert_buf;
}AAC_ELD_ENCODER;

void testCloseAacEldEncoder(AAC_ELD_ENCODER *encoder) {
    if (!encoder) return;
    if (encoder->handle) {
        aacEncClose(&encoder->handle);
    }
    free(encoder->input_buf);
    free(encoder->convert_buf);
    free(encoder);
}

//AOT_ER_AAC_ELD
void* testInitAacEldEncoder(int sample_rate, int bits, int channels) {
	//int bitrate = 2 * channels * sample_rate;
	int bitdepth = 16;
	AACENC_ERROR aac_err;
	int aot = AOT_ER_AAC_ELD;
	CHANNEL_MODE mode;
	AACENC_InfoStruct info = { 0 };
	AAC_ELD_ENCODER *encoder = (AAC_ELD_ENCODER*)calloc(sizeof(AAC_ELD_ENCODER), 1);

	(void)IS_LITTLE_ENDIAN;
	switch (channels) {
		case 1: mode = MODE_1;       break;
		case 2: mode = MODE_2;       break;
		case 3: mode = MODE_1_2;     break;
		case 4: mode = MODE_1_2_1;   break;
		case 5: mode = MODE_1_2_2;   break;
		case 6: mode = MODE_1_2_2_1; break;
		case 7: mode = MODE_1_2_2_2_1; break;
		default:
				fprintf(stderr, "Unsupported channels %d\n", channels);
				goto err;
	}
	/*if (bits != 16) {
		fprintf(stderr, "Unsupported sample depth %d\n", bits);
		goto err;

	}*/
	if (aacEncOpen(&encoder->handle, 0, channels) != AACENC_OK) {
		fprintf(stderr, "Unable to open encoder\n");
		goto err;
	}
	if (aacEncoder_SetParam(encoder->handle, AACENC_AOT, aot) != AACENC_OK) {
		fprintf(stderr, "Unable to set the AOT\n");
		goto err;
	}
	if (aacEncoder_SetParam(encoder->handle, AACENC_SBR_MODE, 0) != AACENC_OK) {
		fprintf(stderr, "Unable to set SBR mode for ELD\n");
		goto err;
	}
	if (aacEncoder_SetParam(encoder->handle, AACENC_TRANSMUX, TT_MP4_RAW) != AACENC_OK) {
		fprintf(stderr, "Unable to set TRANS TYPE for ELD\n");
		goto err;
	}
	if (aacEncoder_SetParam(encoder->handle, AACENC_GRANULE_LENGTH, N_SAMPLE_NUM) != AACENC_OK) {
		fprintf(stderr, "Unable to set SAMPLE NUMBER for ELD\n");
		goto err;
	}
	if (aacEncoder_SetParam(encoder->handle, AACENC_SAMPLERATE, sample_rate) != AACENC_OK) {
		fprintf(stderr, "Unable to set the AOT\n");
		goto err;
	}
	if (aacEncoder_SetParam(encoder->handle, AACENC_CHANNELMODE, mode) != AACENC_OK) {
		fprintf(stderr, "Unable to set the channel mode\n");
		goto err;
	}
	if (aacEncoder_SetParam(encoder->handle, AACENC_CHANNELORDER, 1) != AACENC_OK) {
		fprintf(stderr, "Unable to set the wav channel order\n");
		goto err;
	}

	if (aacEncoder_SetParam(encoder->handle, AACENC_BITRATEMODE, 2) != AACENC_OK) {
		fprintf(stderr, "Unable to set the VBR bitrate mode\n");
		goto err;
	}

	aac_err = aacEncEncode(encoder->handle, NULL, NULL, NULL, NULL);
	if ( aac_err != AACENC_OK) {
		fprintf(stderr, "Unable to initialize the encoder, aac_err=%d\n", aac_err);
		goto err;
	}
	if (aacEncInfo(encoder->handle, &info) != AACENC_OK) {
		fprintf(stderr, "Unable to get the encoder info\n");
		goto err;
	}
	if(bits = 24) {
		bitdepth = 32;
	}
	encoder->input_size = channels * (bitdepth / 8) * info.frameLength;
	encoder->input_buf = (uint8_t*) malloc(encoder->input_size);
	encoder->convert_buf = (int16_t*) malloc(encoder->input_size);


	return encoder;
err:
	testCloseAacEldEncoder(encoder);
	return NULL;
}


static int fdkaacenc_Test(int argc, char *argv[])
{
    printf("=== 测试正常初始化 ===\n");
    AAC_ELD_ENCODER *enc = testInitAacEldEncoder(48000, 16, 2);
    if (enc) {
        printf("初始化成功，input_size=%ld bytes\n", enc->input_size);
        testCloseAacEldEncoder(enc);
    } else {
        printf("初始化失败\n");
    }

    printf("\n=== 测试不支持的位深 ===\n");
    enc = testInitAacEldEncoder(48000, 24, 2);
    if (!enc) printf("正确检测到不支持的位深\n");

    printf("\n=== 测试不支持的声道数 ===\n");
    enc = testInitAacEldEncoder(48000, 16, 7);
    if (!enc) printf("正确检测到不支持的声道数\n");

    return 0;
    
}

CONSOLE_CMD(fdkaacenc, NULL, fdkaacenc_Test, CONSOLE_CMD_MODE_SELF,
            "fdkaacenc")