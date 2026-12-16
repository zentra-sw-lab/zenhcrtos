#ifndef _KERNEL_PLATFORM_REGISTER_H_
#define _KERNEL_PLATFORM_REGISTER_H_
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <malloc.h>
#include <sys/poll.h>
#include <kernel/soc/soc_common.h>
#include <kernel/drivers/snd.h>
#include <kernel/lib/console.h>
#include <kernel/io.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/event_groups.h>
#include <freertos/portable/portmacro.h>
#include <nuttx/queue.h>
#include <nuttx/wqueue.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/completion.h>
#include <hcuapi/pinmux.h>

struct i2so_platform_device {
	const uint32_t irq;
	int status;

	uint8_t remain_buf[32];
	size_t remains;

	void *dma_buf;

	/* uint: byte */
	size_t dma_size;

	/* uint: byte */
	size_t wr;

	/* uint: byte */
	size_t rd;

	/* uint: byte */
	size_t avail;

	/* record the first pts */
	int32_t basetime;
	struct snd_pcm_params params;
	struct completion completion;

	struct snd_soc_platform *platform;
	struct work_s work;
	int ref_cnt;
	struct pinmux_setting *pinmux_data;
	struct pinmux_setting *pinmux_mute;
	bool mute_polar;
	int force_mute;//0: mute gpio control by driver automatically, 1: mute gpio control by appliaction only.
	int target_mute;
	uint8_t volume;
	uint8_t fade_disable;
	uint8_t fade_speed;
	uint8_t stc_checked;
	int stc_check_times;
	int dump_enable;
	uint32_t i2so_rec_size;
	void *record_kshm_hdl;
	void *drc_hdl;
	void *twotone_hdl;
	void *twotone_outbuf;
	int bass_idx;
	int treble_idx;
	int twotone_on_off;
	void *lrbalance_hdl;
	void *lrbalance_outbuf;
	int lrbalance_index;
	int lrbalance_onoff;
	void *eq6_hdl;
	void *eq6_outbuf;
	int eq6_onoff;
	int eq6_mode;
	int mute;
	int flush_time;
	int auto_mute_off;//1: disable auto-mute; 0: enable auto-mute
	int eof;
	void* rescale_hdl;
	SemaphoreHandle_t sem;
	int pinmux_data_inactive;
	int update_stc;
	void *copy_buff;
	size_t copy_size;

	int silence_detect_on;
	int silence_muted;
	int silence_tracking;
	uint32_t silence_detect_ms;
	uint32_t silence_accum_ms;
	uint32_t silence_idle_ms;
	int bytes_per_frame;
};

struct i2sitx_platform_device {
	const uint32_t irq;
	int status;

	uint8_t remain_buf[32];
	size_t remains;

	void *dma_buf;

	/* uint: byte */
	size_t dma_size;

	/* uint: byte */
	size_t wr;

	/* uint: byte */
	size_t rd;

	/* uint: byte */
	size_t avail;
	struct snd_pcm_params params;
	struct completion completion;
	struct snd_soc_platform *platform;
	struct work_s work;
	int ref_cnt;
	struct pinmux_setting *pinmux_data;
	uint8_t volume;
	int eof;
	SemaphoreHandle_t sem;
	void *copy_buffer;
	size_t copy_size;
	void *rescale_hdl;
};

struct i2si_platform_device {
	const uint32_t irq;
	int status;
	void *dma_buf;
	/* uint: byte */
	int dma_size;

	/* uint: byte */
	int wr;

	/* uint: byte */
	int rd;

	/* record the first pts */
	struct snd_pcm_params params;

	struct snd_soc_platform *platform;
	struct work_s work;

	uint8_t ch_layout;
	uint8_t volume;
	uint8_t fade_en;
	uint8_t fade_step;
	struct pinmux_setting *pinmux_data;
};

#if defined(CONFIG_SOC_HC15XX) || defined(CONFIG_SOC_HC16XX)

struct platform_device {
	const uint32_t irq;
	int status;
	void *dma_buf;
	/* uint: byte */
	int dma_size;
	int sub_dma_size;

	/* uint: byte */
	int *wr;

	/* uint: byte */
	int rd;

	/* record the first pts */
	struct snd_pcm_params params;

	struct snd_soc_platform *platform;
	struct work_s work;
	struct pinmux_setting *pinmux_data;
};
extern struct platform_device pdmi0_platform_dev;
extern struct platform_device tdmi_platform_dev;

struct pcmi0_platform_device {
	const uint32_t irq;
	int status;
	void *dma_buf;
	/* uint: byte */
	int dma_size;
	int sub_dma_size;

	/* uint: byte */
	int *wr;

	/* uint: byte */
	int rd;

	/* record the first pts */
	struct snd_pcm_params params;
	EventGroupHandle_t event;

	struct snd_soc_platform *platform;
	struct work_s work;
	struct pinmux_setting *pinmux_data;
};
struct i2si012_platform_device {
	const uint32_t irq;
	int status;
	void *dma_buf;
	/* uint: byte */
	int dma_size;
	int sub_dma_size;

	/* uint: byte */
	int *wr;

	/* uint: byte */
	int rd;

	/* record the first pts */
	struct snd_pcm_params params;
	EventGroupHandle_t event;

	struct snd_soc_platform *platform;
	struct work_s work;
	struct pinmux_setting *pinmux_data;

};
extern struct i2si012_platform_device i2si0_platform_dev;
extern struct i2si012_platform_device i2si1_platform_dev;
extern struct i2si012_platform_device i2si2_platform_dev;

#elif defined(CONFIG_SOC_HC17XX)

struct pcmi0_platform_device {
	const uint32_t irq;
	int status;
	void *dma_buf;
	/* uint: byte */
	int dma_size;
	int sub_dma_size;

	/* uint: byte */
	int wr;

	/* uint: byte */
	int rd;

	/* record the first pts */
	struct snd_pcm_params params;
	EventGroupHandle_t event;

	struct snd_soc_platform *platform;
	struct work_s work;
	struct pinmux_setting *pinmux_data;
};

#endif

struct pcmi1_platform_device {
	const uint32_t irq;
	int status;
	void *dma_buf;
	/* uint: byte */
	int dma_size;
	int sub_dma_size;

	/* uint: byte */
	int *wr;

	/* uint: byte */
	int rd;

	/* record the first pts */
	struct snd_pcm_params params;
	EventGroupHandle_t event;

	struct snd_soc_platform *platform;
	struct work_s work;
	struct pinmux_setting *pinmux_data;
};

struct pcmi2_platform_device {
	const uint32_t irq;
	int status;
	void *dma_buf;
	/* uint: byte */
	int dma_size;
	int sub_dma_size;

	/* uint: byte */
	int *wr;

	/* uint: byte */
	int rd;

	/* record the first pts */
	struct snd_pcm_params params;
	EventGroupHandle_t event;

	struct snd_soc_platform *platform;
	struct work_s work;
	struct pinmux_setting *pinmux_data;
};

#ifdef CONFIG_SOC_HC17XX

struct pdm_platform_device {
	const uint32_t irq;
	int status;
	void *dma_buf;
	/* uint: byte */
	int dma_size;
	int sub_dma_size;

	/* uint: byte */
	int wr;

	/* uint: byte */
	int rd;

	/* record the first pts */
	struct snd_pcm_params params;

	struct snd_soc_platform *platform;
	struct work_s work;
	struct pinmux_setting *pinmux_data;
};
extern struct pdm_platform_device pdmi0_platform_dev;

struct tdm_platform_device {
	const uint32_t irq;
	int status;
	void *dma_buf;
	/* uint: byte */
	int dma_size;
	int sub_dma_size;

	/* uint: byte */
	int wr;

	/* uint: byte */
	int rd;

	/* record the first pts */
	struct snd_pcm_params params;

	struct snd_soc_platform *platform;
	struct work_s work;
	struct pinmux_setting *pinmux_data;
};

struct i2si0_platform_device {
	const uint32_t irq;
	int status;
	void *dma_buf;
	/* uint: byte */
	int dma_size;
	int sub_dma_size;

	/* uint: byte */
	int wr;

	/* uint: byte */
	int rd;

	/* record the first pts */
	struct snd_pcm_params params;
	EventGroupHandle_t event;

	struct snd_soc_platform *platform;
	struct work_s work;
	struct pinmux_setting *pinmux_data;

};
extern struct tdm_platform_device tdmi_platform_dev;
extern struct i2si0_platform_device i2si0_platform_dev;
extern struct i2si_platform_device i2sib_platform_dev;
extern struct i2so_platform_device i2sob_platform_dev;


#endif
extern struct i2si_platform_device i2si_platform_dev;
extern struct i2so_platform_device i2so_platform_dev;
extern struct i2sitx_platform_device i2sitx_platform_dev;
extern struct i2sitx_platform_device i2sitxb_platform_dev;


extern struct spin_platform_device spin_platform_dev;


extern struct pcmi0_platform_device pcmi0_platform_dev;
extern struct pcmi1_platform_device pcmi1_platform_dev;
extern struct pcmi2_platform_device pcmi2_platform_dev;

extern struct snd_soc_platform_driver pcmi0_platform_driver;
extern struct snd_soc_platform_driver pcmi1_platform_driver;
extern struct snd_soc_platform_driver pcmi2_platform_driver;
extern struct snd_soc_platform_driver i2so_platform_driver;
extern struct snd_soc_platform_driver i2sitx_platform_driver;
extern struct snd_soc_platform_driver i2sitxb_platform_driver;

extern struct snd_soc_platform_driver i2si_platform_driver;
extern struct snd_soc_platform_driver tdmi_platform_driver;
extern struct snd_soc_platform_driver pdmi0_platform_driver;
extern struct snd_soc_platform_driver spin_platform_driver;
extern struct snd_soc_platform_driver i2si0_platform_driver;
extern struct snd_soc_platform_driver i2si1_platform_driver;
extern struct snd_soc_platform_driver i2si2_platform_driver;
extern struct snd_soc_platform_driver i2sob_platform_driver;
extern struct snd_soc_platform_driver i2sib_platform_driver;

#endif
