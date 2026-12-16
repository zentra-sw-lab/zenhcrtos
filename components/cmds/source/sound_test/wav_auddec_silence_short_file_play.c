#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <hcuapi/snd.h>
#include <hcuapi/avsync.h>
#include "wavreader.h"
#include <hcuapi/auddec.h>
#include <hcuapi/common.h>
#include <pthread.h>
#include <kernel/lib/console.h>

static int stop_play = 0;
static pthread_t thread_id = 0;
static pthread_mutex_t lock_mutex ;
static char *wav_file_name[] = {
	"silence.wav", "SetKeySound.wav","PageBack.wav", "PressYesNo.wav", "MoveYesNo.wav", "FlyIn_V.wav", "SelectGame.wav",  
};
	
#define PLAY_WAV_FILE_NUM sizeof(wav_file_name) / sizeof(wav_file_name[0])
#define PLAY_WAV_NO_INIT 0

struct cube_wav_filebuf_t {
	uint8_t *buf;
	long size;
};
static struct cube_wav_filebuf_t cube_wav_filebuf[PLAY_WAV_FILE_NUM];

static int tar_play_id = 0;
static int tar_play_name = PLAY_WAV_NO_INIT;
static int audio_fd = -1;
static int cur_play_id = 0;

typedef enum play_wav_file_name_e {
	SILENCE,
	SET,
	PLAYBACK,
	PRESS,
	MOVE,
	FLY,
	SELECT,
	MAX,
}play_wav_file_name_e;

static int auddec_init(int channels, int bitsPerSample, int sampleRate)//AUDDEC_START
{
	int fd, ret;
	struct audio_config cfg = {0};

	fd = open("/dev/auddec" , O_RDWR);
	if (fd < 0) {
		printf("open auddec err\n");
		return fd;
	}

	cfg.channels = channels;
	cfg.bits_per_coded_sample = bitsPerSample;
	if (cfg.bits_per_coded_sample == 8) {
		cfg.codec_id = HC_AVCODEC_ID_PCM_U8;
	} else if (cfg.bits_per_coded_sample == 16) {
		cfg.codec_id = HC_AVCODEC_ID_PCM_S16LE;
	} else if (cfg.bits_per_coded_sample == 32) {
		cfg.codec_id = HC_AVCODEC_ID_PCM_S32LE;
	}

	cfg.sample_rate = sampleRate;
	cfg.sync_mode = 0;
	cfg.dma_buffer_time = 150;
	cfg.kshm_size = 3000;

	ret = ioctl(fd, AUDDEC_INIT, &cfg);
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

static void auddec_decode(int fd, play_wav_file_name_e name, uint8_t *audio_frame, long packet_size)//write
{

	int ret = 0;
	AvPktHd pkthd = { 0 };
	pkthd.dur = 0;
	pkthd.size = (uint32_t)packet_size;
	pkthd.flag = AV_PACKET_ES_DATA;
	pkthd.pts = -1;
	do {
		if (ret = (write(fd, (uint8_t *)&pkthd, sizeof(AvPktHd)) == sizeof(AvPktHd)))
			break;
        usleep(100);
	} while (!stop_play && cur_play_id == tar_play_id);

	if (ret) {
		do {
			if (write(fd, audio_frame, packet_size) == (int)packet_size)
				break;
	        usleep(100);
		} while (1);
	}
	return ;
}

static int play_wav(int fd, play_wav_file_name_e name, uint8_t *audio_frame, long packet_size)
{
	uint8_t *ptr = audio_frame;
	long remain = packet_size;
	long write_size = 512;
	do {
		if((cur_play_id != tar_play_id) && (!stop_play))
			break;
		write_size = (512 < remain) ? 512 : remain;
		//printf("remain %ld\n",remain);
		auddec_decode(fd, name, ptr, write_size);
		ptr += write_size;
		remain -= write_size;
		
	} while ((remain > 0 )&& (cur_play_id == tar_play_id) && (!stop_play));//

	return 0;
}

static int paly_wav_flie_init(uint32_t num)
{
	printf("%s %d num = %ld\n", __func__, __LINE__, num);
	char *wav_path = "/media/sda1/cube1/";
	char wav_name[50];
	FILE *wav_file = NULL;
	int data_size = 0;
	long result;
	if(num > PLAY_WAV_FILE_NUM)
		num = PLAY_WAV_FILE_NUM;

	for (uint32_t i = 0; i < num; i++) {
		memset(wav_name, 0, sizeof(wav_name));
		strcat(wav_name, wav_path);
		strcat(wav_name, wav_file_name[i]);
		wav_file = fopen(wav_name, "rb");
		if (!wav_file) {
			printf("fopen file \"%s\" fail, please check the file\n", wav_name);
			return -1;
		}

		fseek(wav_file, 40, SEEK_SET);
		fread(&data_size, 1, 4, wav_file);
		fseek(wav_file, 0, SEEK_END);
		cube_wav_filebuf[i].size = data_size < (ftell(wav_file) - 44) ? data_size : (ftell(wav_file) - 44);
		fseek(wav_file, 44, SEEK_SET);

		cube_wav_filebuf[i].buf = (uint8_t *)malloc(cube_wav_filebuf[i].size);
		if (cube_wav_filebuf[i].buf == NULL) {
			fclose(wav_file);
			perror("Error allocating memory");
			return -1;
		}
		printf("file[%ld] %s,buf= %p,buf_end = %p\n",i, wav_name, cube_wav_filebuf[i].buf, cube_wav_filebuf[i].buf + cube_wav_filebuf[i].size);
		result = fread(cube_wav_filebuf[i].buf, 1, cube_wav_filebuf[i].size, wav_file);
		if (result != cube_wav_filebuf[i].size) {
			printf("%ld %ld\n", cube_wav_filebuf[i].size, result);
			fclose(wav_file);
			free(cube_wav_filebuf[i].buf);
			perror("Error reading file");
			return -1;
		}
		{
			uint8_t *data = cube_wav_filebuf[i].buf;
			printf("data : 0x%x, 0x%x, 0x%x, 0x%x\n", data[0], data[1], data[2], data[3]);
		}
		fclose(wav_file);
	}
	return 0;
}

static int cube_set_play_name(int argc, char **argv)
{
	//pthread_mutex_lock(&lock_mutex);
	tar_play_name = atoi(argv[1]);
	tar_play_id++;
	printf("cube_set_play_name:%d\n",tar_play_name);
	//pthread_mutex_unlock(&lock_mutex);
	return 0;
}

static void * cube_play_thread(void* args)
{
	int ret = 0;
	play_wav_file_name_e name;
	 do {
		if (cur_play_id != tar_play_id) {
			name = tar_play_name;
			if(name >= MAX)
				name = SILENCE;
			printf("play other wav %d\n",tar_play_name);
			cur_play_id = tar_play_id;
		} else {
			name = SILENCE;
		}
		ret = play_wav(audio_fd, name, cube_wav_filebuf[name].buf, cube_wav_filebuf[name].size);
		usleep(1000);
	} while (!stop_play);
	printf("\n************************************\nbreak cube_play_thread\n");
	return NULL;
}

static int cube_bg_music_play_task_start(int argc, char **argv)
{
	int ret = 0;
	stop_play = 0;
	paly_wav_flie_init(PLAY_WAV_FILE_NUM);
	if(audio_fd < 0) {
		audio_fd = auddec_init(2, 16, 11025);
		printf("audio_fd = %d\n", audio_fd);
	}

	if (audio_fd < 0) {
		printf("audio_fd <0,return\n");
		return 0;
	}
	pthread_mutex_init(&lock_mutex, NULL);
	pthread_attr_t attr;
	//create the message task
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x4000);
	
	ret = pthread_create(&thread_id, &attr, cube_play_thread, NULL);
	if(ret) {
		return -1;
	}
	pthread_attr_destroy(&attr);
	return 0;
}

static int cube_bg_music_play_task_stop(int argc, char **argv)
{
	stop_play = 1;
	if(thread_id) {
		pthread_join(thread_id, NULL);
		thread_id = 0;
		pthread_mutex_destroy(&lock_mutex);
	}
	close(audio_fd);
	audio_fd = -1;
	return 0;
}

CONSOLE_CMD(silence_play_task_start, "snd", cube_bg_music_play_task_start, CONSOLE_CMD_MODE_SELF,"music_play_task_start")
CONSOLE_CMD(silence_play_task_stop, "snd", cube_bg_music_play_task_stop, CONSOLE_CMD_MODE_SELF, "music_play_task_stop")
CONSOLE_CMD(auddec_set_wav_name, "snd", cube_set_play_name, CONSOLE_CMD_MODE_SELF, "set_wav_name 0/1/2/3/4/5/6")
