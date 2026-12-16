
#include "app_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <pthread.h>
#include <hcuapi/avsync.h>
#include <hcuapi/snd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <hcuapi/dumpstack.h>
#include <hcuapi/kshm.h>
#include <hcuapi/common.h>
#include "media_spectrum.h"
#include "mp_spectdis.h"
#include "app_config.h"

#define PCMREC_DEV "/dev/pcmrec"
#define I2SO_DEV "/dev/sndC0i2so"
#define KSHM_DEV "/dev/kshmdev"

#define READ_SIZE (2400)
#define SPECTRUM_COLUMN (10)
#define MAX_SPECTRUM_COLUMN (30)
#define REFRESH_INTERVAL (12) // per 12 * 8 ms to refresh

#ifdef AUDIO_SPECTRUM_SUPPORT
extern int *snd_spectrum_run(int *data, int ch, int bitdepth, int rate, int size, int *collumn_num);
extern void snd_spectrum_stop(void);
#endif
static bool stop_i2so_spectrum = 0;
static pthread_t i2so_spectrum_thread_id = 0;
int *spectrum = NULL;

void * get_music_spect_data(void)
{
    return spectrum;
}

#ifdef LOCAL_PLAY_SND_BY_ALSA
static inline bool arrays_equal(int arr1[], int arr2[], int size) {
    for (int i = 0; i < size; i++) {
        if (arr1[i] != arr2[i]) {
            return false;
        }
    }
    return true;
}

static void *i2so_spectrum_thread(void *args)
{
    int i2so_fd = -1;
    int rec_fd = -1;
    int column_num = SPECTRUM_COLUMN;
    int ret;
    unsigned char *data = NULL;
    struct snd_hw_info hw_info = {0};
    int old_spectrum[MAX_SPECTRUM_COLUMN];
    int sleep_times;

    printf("alsa pcm rec\n");
    rec_fd = open(PCMREC_DEV, O_RDONLY);
    if (rec_fd < 0) {
        printf("error: can not open pcmrec dev \n");
        goto err;
    }

    i2so_fd = open(I2SO_DEV, O_WRONLY);
    if (i2so_fd < 0) {
        printf("error: can not open i2so dev \n");
        goto err;
    }

    data = (unsigned char *)malloc(READ_SIZE);
    if (!data) {
        printf("error: malloc read_buf failed \n");
        goto err;
    }

    while (!stop_i2so_spectrum) {
        sleep_times = 0;
        ret = read(rec_fd, data, READ_SIZE);
        if (ret < READ_SIZE) {
            usleep(5 * 1000);
            continue;
        }

        ret = ioctl(i2so_fd, SND_IOCTL_GET_HW_INFO, &hw_info);
        if (ret ||
            hw_info.pcm_params.channels == 0 ||
            hw_info.pcm_params.bitdepth == 0 ||
            hw_info.pcm_params.rate == 0) {
            usleep(5 * 1000);
            continue;
        }

#ifdef AUDIO_SPECTRUM_SUPPORT
        spectrum = snd_spectrum_run((int *)data,
            hw_info.pcm_params.channels,
            (hw_info.pcm_params.bitdepth == 16) ? 16 : 24,
            hw_info.pcm_params.rate,
            READ_SIZE, &column_num);
        if (arrays_equal(spectrum, old_spectrum, column_num)) {
            usleep(1 * 1000);
            continue;
        }
        memcpy(old_spectrum, spectrum, column_num * sizeof(int));
#endif

        //printf("music_spect_refresh_dis %d %d %d %d %d %d %d %d %d %d\n",
        //    spectrum[0], spectrum[1], spectrum[2], spectrum[3], spectrum[4],
        //    spectrum[5], spectrum[6], spectrum[7], spectrum[8], spectrum[9]);
        music_spect_refresh_dis();

        /* Refresh UI spectrum for about every 100ms */
        while (!stop_i2so_spectrum && (sleep_times++ < REFRESH_INTERVAL)) {
            usleep(8 * 1000);
        }
    }

    snd_spectrum_stop();

err:
    printf("i2so rec exit\n");
    if (rec_fd >= 0) {
        close(rec_fd);
    }

    if (i2so_fd >= 0) {
        close(i2so_fd);
    }

    if (data) {
        free(data);
    }

    (void)args;
    return NULL;

}
#else
static void *i2so_spectrum_thread(void *args)
{
    int snd_in_fd = -1;
    int collumn_num = SPECTRUM_COLUMN;
    int ch = 2;
    struct kshm_info audio_read_hdl = {0};

    struct snd_hw_info hw_info = {0};
    uint32_t rec_buf_size = 0;
    void *tmp_buf = NULL;
    int tmp_buf_size = 0;
    int ret = 0;
    int time_elapsed = 0;
    int startup = 1;
    // int *spectrum = NULL;
    // int spect_count=0;
    snd_in_fd = open(I2SO_DEV, O_WRONLY);
    if (snd_in_fd < 0) {
        printf("error: can not open i2so dev \n");
        goto err;
    }

    rec_buf_size = 300 * 1024;
    ret = ioctl(snd_in_fd, SND_IOCTL_SET_RECORD, rec_buf_size);
    printf("ret0 %d\n", ret);
    //ret = ioctl(snd_in_fd, SND_IOCTL_GET_HW_INFO, &hw_info);
    //printf("ret1 %d\n", ret);
    ret |= ioctl(snd_in_fd, KSHM_HDL_ACCESS, &audio_read_hdl);

#ifdef __linux__
    int akshm_fd = open(KSHM_DEV, O_RDONLY);
    if (akshm_fd < 0) {
        goto err;
    }

    ret |= ioctl(akshm_fd, KSHM_HDL_SET, &audio_read_hdl);

#endif

    printf("ret2 %d\n", ret);
    if (ret) {
        printf("set i2so rec failed %d\n", ret);
        ioctl(snd_in_fd, SND_IOCTL_FREE_RECORD, 0);
        goto err;
    }
    printf("i2so rec start\n");

    while (!stop_i2so_spectrum) {
        AvPktHd hdr = {0};
#ifdef __HCRTOS__
        while (kshm_read((kshm_handle_t)&audio_read_hdl, &hdr, sizeof(AvPktHd))
            != sizeof(AvPktHd) && !stop_i2so_spectrum)
#else
        while (read(akshm_fd, &hdr, sizeof(AvPktHd))
            != sizeof(AvPktHd) && !stop_i2so_spectrum)
#endif
        {
            usleep(10*1000);
        }

        if (tmp_buf_size < hdr.size) {
            tmp_buf = realloc(tmp_buf, hdr.size);
            if (!tmp_buf) {
                printf("no memory\n");
                break;
            }
            tmp_buf_size = hdr.size;
        }
#ifdef __HCRTOS__
        while ((ret = kshm_read((kshm_handle_t)&audio_read_hdl, tmp_buf, hdr.size))
            != hdr.size && !stop_i2so_spectrum)
#else
        while ((ret = read(akshm_fd, tmp_buf, hdr.size))
            != hdr.size && !stop_i2so_spectrum)
#endif
        {
            if(ret == KSHM_RESETED)
                break;
            usleep(20*1000);
        }
        if(ret == KSHM_RESETED){
            continue;
        }

        ret = ioctl(snd_in_fd, SND_IOCTL_GET_HW_INFO, &hw_info);
        if (ret || hw_info.pcm_params.channels == 0 || hw_info.pcm_params.bitdepth == 0 || hw_info.pcm_params.rate == 0) {
            continue;
        }
#ifdef AUDIO_SPECTRUM_SUPPORT
        spectrum = snd_spectrum_run(tmp_buf, hw_info.pcm_params.channels,
            (hw_info.pcm_params.bitdepth == 16) ? 16 : 24, hw_info.pcm_params.rate, hdr.size, &collumn_num);
#endif
        if (hw_info.pcm_params.bitdepth == 16)
            time_elapsed += ((hdr.size / hw_info.pcm_params.channels) >> 1) * 1000 / hw_info.pcm_params.rate;
        else
            time_elapsed += ((hdr.size / hw_info.pcm_params.channels) >> 2) * 1000 / hw_info.pcm_params.rate;

        if (startup || time_elapsed >= 100) {
            /* Refresh UI spectrum for every 100ms */
            music_spect_refresh_dis();
            time_elapsed = 0;
            startup = 0;
        }

        usleep(8*1000);
    }

    ioctl(snd_in_fd, SND_IOCTL_FREE_RECORD, 0);
    snd_spectrum_stop();

err:
    printf("i2so rec exit\n");
    if (snd_in_fd >= 0) {
        close(snd_in_fd);
    }

    if (tmp_buf) {
        free(tmp_buf);
    }
#ifdef __linux__
    if (akshm_fd > 0)
        close(akshm_fd);
#endif
    (void)args;
    return NULL;
}
#endif

 int music_spectrum_stop(void)
{
    stop_i2so_spectrum = 1;
    if (i2so_spectrum_thread_id)
        pthread_join(i2so_spectrum_thread_id, NULL);
    i2so_spectrum_thread_id = 0;
    printf("\n>>> %s\n\n", __func__);

    return 0;
}

int music_spectrum_start()
{
    pthread_attr_t attr;
    if (i2so_spectrum_thread_id) {
           music_spectrum_stop();
    }

    stop_i2so_spectrum = 0;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x1000);
    if (pthread_create(&i2so_spectrum_thread_id, &attr, i2so_spectrum_thread, NULL)) {
        printf("create i2so spectrum thread failed\n");
    }
    printf("\n>>> %s\n\n", __func__);
    pthread_attr_destroy(&attr);

    return 0;
}
