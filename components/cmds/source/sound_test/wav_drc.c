#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <kernel/lib/console.h>
#include <hcuapi/snd.h>
#include <hcuapi/avsync.h>
#include "wavreader.h"
#include <hcuapi/auddec.h>
#include <hcuapi/common.h>
#include <pthread.h>
#include "wav_header.h"


static int stop_play = 0;
static pthread_t wav_thread_id  = 0; 
FILE *wav_out_file = NULL;
void *drc_hdl = NULL;
static float gain_dBFS;
static float peak_dBFS;
static int wav_channels;
static int wav_bitdepth;
static int wav_rate;

extern void audio_drc_set_param(float gain, float peak_limit);
extern void *audio_drc_init(int rate, int channels, int bitdepth);
extern void audio_drc_deinit(void *drc);
extern int audio_drc_handle(void *handle,
	void *data_in, int in_frames,void **data_out, uint32_t buf_size);

static void play_wav_file(char *wav_name)
{

	FILE *wav_file;
	int ret;
	uint32_t inputSize = 2048;
	uint8_t *inputBuf = NULL;
	void *outputBuf = NULL;
	uint32_t data_size = 0;
	wav_file = fopen(wav_name, "rb");
	if (!wav_file) {
		printf("fopen file \"%s\" fail, please check the file\n", wav_name);
		return;
	}
	printf("fopen infile ok\n");

	inputBuf = (uint8_t*) malloc(inputSize);
	if (!inputBuf) {
		fclose(wav_file);
		printf("no mem\n");
		return;
	}

	struct wave_header header = { 0 };
	snd_generate_wave_header(&header , wav_rate , wav_bitdepth , wav_channels);
	if (wav_out_file) {
		fwrite(&header , sizeof(struct wave_header) , 1 , wav_out_file);
	}

	if (wav_file) {
		fseek(wav_file, 40, SEEK_SET);
		fread(&data_size, 1, 4, wav_file);
	}

	if (data_size == 0)
		data_size = 0xffffffff;

	while (!stop_play && data_size > 0) {
		ret = fread(inputBuf, 1, (inputSize > data_size) ? data_size : inputSize, wav_file);
		if (ret <= 0) {
			break;
		}
		data_size -= ret;
		ret = audio_drc_handle(drc_hdl, inputBuf, inputSize / (wav_channels * (wav_bitdepth / 8)), &outputBuf, inputSize);
		if (ret) {
			printf("audio_drc_handle error\n");
			break;
		}
		if (wav_out_file) {
			fwrite(outputBuf, inputSize, 1, wav_out_file);
		}
	}
	printf("eos stop\n");
	free(inputBuf);
	if (wav_file) {
		fclose(wav_file);
		wav_file = NULL;
	}
	if (wav_out_file) {
		fseek(wav_out_file, 40, SEEK_SET);
		fwrite(&data_size, 1, 4, wav_out_file);
		fclose(wav_out_file);
		wav_out_file = NULL;
	}
	if (drc_hdl) {
		if (outputBuf) {
			free(outputBuf);
			outputBuf = NULL;
		}
		audio_drc_deinit(drc_hdl);
		drc_hdl = NULL;
	}
}

static void *wav_drc_process_thread(void *arg)
{
	int ret = 0;
	void *wav;
	int format, sampleRate, channels, bitsPerSample;

	char *wav_name = (char *)arg;
	wav = wav_read_open(wav_name);

	if (!wav) {
		printf("wav_read_open %s fail\n", wav_name);
		free(arg);
		return NULL;
	}

	if (!wav_get_header(wav, &format, &channels, &sampleRate, &bitsPerSample, NULL)) {
		printf("wav_get_header %s fail\n", wav_name);
		wav_read_close(wav);
		free(arg);
		return NULL;
	}

	if(format != 1 && (bitsPerSample != 16 || bitsPerSample != 8 || bitsPerSample != 32)) {
		printf("unspport wav file %s,format %d, bitsPerSample %d\n", wav_name, format, bitsPerSample);
		wav_read_close(wav);
		free(arg);
		return NULL;
	}
	wav_channels = channels;
	wav_bitdepth = bitsPerSample;
	wav_rate = sampleRate;
	audio_drc_set_param(gain_dBFS, peak_dBFS);//need before audio_drc_init
	printf("audio_drc_set_param:gain_dBFS %f,peak_dBFS %f\n", gain_dBFS, peak_dBFS);
	drc_hdl = audio_drc_init(sampleRate, channels, bitsPerSample);
	wav_read_close(wav);
	play_wav_file(wav_name);
	free(arg);
	return NULL;
}


static int wav_drc_start(int argc, char *argv[])
{
	int ret = 0;
	if (argc < 5) {
		printf("wav_drc_start /media/sda1/in.wav /media/sda1/out.wav 5(gain) -5(peak)\n");
		return -1;
	}
	wav_out_file = fopen(argv[2],"wb");
	gain_dBFS = atof(argv[3]);
	peak_dBFS = atof(argv[4]);
	stop_play = 0;
	ret = pthread_create(&wav_thread_id, NULL, wav_drc_process_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int wav_drc_stop(int argc, char *argv[])
{
	stop_play = 1;
	if(wav_thread_id)
		pthread_join(wav_thread_id, NULL);
	wav_thread_id = 0;
	return 0;
}

CONSOLE_CMD(wav_drc_start, "snd", wav_drc_start, CONSOLE_CMD_MODE_SELF,"wav_drc_start infile outfile gain peak")
CONSOLE_CMD(wav_drc_stop, "snd", wav_drc_stop, CONSOLE_CMD_MODE_SELF, "wav_drc_stop")
