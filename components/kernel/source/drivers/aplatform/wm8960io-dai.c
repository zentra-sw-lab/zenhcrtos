#include <stdlib.h>
#include <string.h>
#include <kernel/soc/soc_common.h>
#include <kernel/drivers/snd.h>
#include <kernel/io.h>
#include <kernel/lib/console.h>
#include <nuttx/i2c/i2c_master.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <nuttx/fs/fs.h>
#include <kernel/elog.h>
#include <kernel/ld.h>
#include <kernel/delay.h>
#include <kernel/lib/fdt_api.h>

struct dai_device {
	struct snd_capability cap;
	int fd;
	const char *i2c_dev;
};

/*
 * Some devices do not support rates lower than 44100, remove those
 * low rates from the capability.
 */
#define SND_PCM_RATE_32K48K                                                    \
	(/*SND_PCM_RATE_8000 | SND_PCM_RATE_12000 | SND_PCM_RATE_16000 |         \
	 SND_PCM_RATE_24000 | SND_PCM_RATE_32000 | */SND_PCM_RATE_48000 /*|        \
	 SND_PCM_RATE_64000 | SND_PCM_RATE_96000 | SND_PCM_RATE_128000 |       \
	 SND_PCM_RATE_192000*/)

#define SND_PCM_RATE_44_1K                                                     \
	(/*SND_PCM_RATE_5512 | SND_PCM_RATE_11025 | SND_PCM_RATE_22050 | \
	*/SND_PCM_RATE_44100 /*| SND_PCM_RATE_88200 | SND_PCM_RATE_176400*/)

static struct dai_device dai_dev = {
	.cap =
		{
			.rates = (SND_PCM_RATE_32K48K | SND_PCM_RATE_44_1K),
			.formats =
				(SND_PCM_FMTBIT_S8 | SND_PCM_FMTBIT_U8 |
				 SND_PCM_FMTBIT_S16_LE | SND_PCM_FMTBIT_U16_LE |
				 SND_PCM_FMTBIT_S24_LE | SND_PCM_FMTBIT_U24_LE),
		},
};

static int es_write_reg(int fd, uint8_t slave_addr, uint8_t reg_addr, uint8_t data)
{
	int ret = 0;
	uint8_t wdata[2] = {0,0};
	wdata[0] = reg_addr;
	wdata[1] = data;
	struct i2c_transfer_s xfer;
	struct i2c_msg_s i2c_msg = {0};
	xfer.msgv = &i2c_msg;
	xfer.msgv->addr = slave_addr;
	xfer.msgv->flags = 0x0;
	xfer.msgv->buffer = wdata;
	xfer.msgv->length = 2;
	xfer.msgc         = 1;

	ret = ioctl(fd,I2CIOC_TRANSFER,&xfer);
	if (ret < 0) {
		printf ("i2c write failed\n");
	}
	return ret;
}

static int WM8960_Write_Reg(int fd, uint8_t reg_addr, uint16_t pdata)
{
	int ret = 0;
	uint8_t slave_addr = 0x34 >> 1;
	uint8_t data1;
	uint8_t data2;

	data1 = (reg_addr << 1) | ((uint8_t)((pdata >> 8) & 0x0001));
	data2 = (uint8_t)(pdata & 0x00ff);

	do {
		ret =  es_write_reg(fd, slave_addr, data1, data2);
		if (ret < 0)
			msleep(5);
	} while (ret < 0);

	printf("reg_addr 0x%x, pdata 0x%x\n", reg_addr, pdata);

	return 0;
}

static int wm8960_dai_hw_params(struct snd_soc_dai *dai, struct snd_pcm_params *params)
{
	return 0;
}

static int wm8960_dai_trigger(struct snd_soc_dai *dai, unsigned int cmd)
{
	return 0;
}

static int wm8960_dai_ioctl(struct snd_soc_dai *dai, unsigned int cmd, void *arg)
{
	return 0;
}

static int wm8960_dai_get_capability(struct snd_soc_dai *dai,
				   struct snd_capability *cap)
{
	struct dai_device *dev = dai->priv;

	memcpy(cap, &dev->cap, sizeof(*cap));

	return 0;
}

static int wm8960_dai_hw_free(struct snd_soc_dai *dai)
{
	return 0;
}

static struct snd_soc_dai_driver wm8960_dai_driver = {
	.hw_params = wm8960_dai_hw_params,
	.trigger = wm8960_dai_trigger,
	.ioctl = wm8960_dai_ioctl,
	.get_capability = wm8960_dai_get_capability,
	.hw_free = wm8960_dai_hw_free,
};

static struct snd_soc_dai wm8960i2si_dai = {
	.name = "wm8960-isi-dai",
	.driver = &wm8960_dai_driver,
	.priv = &dai_dev,
};

static struct snd_soc_dai wm8960i2so_dai = {
	.name = "wm8960-iso-dai",
	.driver = &wm8960_dai_driver,
	.priv = &dai_dev,
};

int wm8960io_dai_init(void)
{
	int np;
	const char *status;

	np = fdt_node_probe_by_path("/hcrtos/wm8960");
	if (np < 0) {
		return 0;
	}

	if (fdt_get_property_string_index(np, "i2c-devpath", 0, &dai_dev.i2c_dev)) {
		return 0;
	}

	if (!fdt_get_property_string_index(np, "status", 0, &status) &&
	!strcmp(status, "disabled")) {
		return 0;
	}

	snd_soc_register_dai(&wm8960i2si_dai);
	snd_soc_register_dai(&wm8960i2so_dai);
}

static int wm8960io_reg_set(int argc, char *argv[])
{
	int addr = strtol(argv[1], NULL, 0);//atoi(argv[1]);
	int value = strtol(argv[2], NULL, 0);//atoi(argv[2]);
	if (!dai_dev.i2c_dev) {
		printf("dai no i2c \n");
		return 0;
	}
    int fd = open(dai_dev.i2c_dev, O_RDWR);
	if(fd < 0){
		printf("i2c open error\n");
		return 0;
	}
	WM8960_Write_Reg(fd, addr, (uint16_t)value);
	printf("wm8960i_pcmi_set:addr %d, value %d\n", addr, value);
	close(fd);    
	return 0;
}


CONSOLE_CMD(wm8960io_reg_set, "snd", wm8960io_reg_set, CONSOLE_CMD_MODE_SELF,"wm8960io_reg_set addr value")

#include <kernel/module.h>

int reset_wm8960(void)
{
	//open clock;
	struct snd_pcm_params params = {0};
	int fd;
	uint8_t res = 0;

	if (!dai_dev.i2c_dev) {
		return 0;
	}

	fd = open("/dev/sndC0i2so", O_WRONLY);
	if (fd < 0)
		return 0;

	params.channels = 1;
	params.period_size = 1536;
	params.align = 0;
	params.rate = 48000;
	params.periods = 8;
	params.bitdepth = 16;
	params.start_threshold = 2;
	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.sync_mode = 0;
	snd_pcm_uframes_t poll_size = 1536;

	ioctl(fd, SND_IOCTL_HW_PARAMS, &params);
	ioctl(fd, SND_IOCTL_AVAIL_MIN, &poll_size);
	ioctl(fd, SND_IOCTL_START, 0);
	ioctl(fd, SND_IOCTL_DROP, 0);
	ioctl(fd, SND_IOCTL_HW_FREE, 0);
	close(fd);

	//open cjc8988's dac & adc
	fd = open(dai_dev.i2c_dev, O_RDWR);
	if (fd < 0) {
		printf("wn8960io i2c open error\n");
		return -1;
	}
	/*set i2c config timeout: us*/
	ioctl(fd,I2CIOC_TIMEOUT,100);

	/* R5, ADC & DAC control */
	printf("wm8960 i2s mode\r\n");
	res = WM8960_Write_Reg(fd, 0x0f, (uint16_t)0x0000);
	res =  WM8960_Write_Reg(fd, 0x19, 0x1e8);
	res += WM8960_Write_Reg(fd, 0x1A, (1 << 8) | (1 << 7) | (1 << 6) | (1 << 5) | (1 << 4) | (1 << 3));
	res += WM8960_Write_Reg(fd, 0x2F, 0x3c);
	if(res != 0)  {
		printf("Source set fail !!\r\n");
		printf("Error code: %d\r\n",res);
	//return res;
	}

	WM8960_Write_Reg(fd, 0x04, (uint16_t)0x0000);
	WM8960_Write_Reg(fd, 0x07, (uint16_t)0x0082);//0x02 is i2s;0x00 is rj16; 0x01 lj;0x08 is rj24;
	printf("wm8960_dai_hw_params:07h set 0x82\n");

	//Configure HP_L and HP_R OUTPUTS
	WM8960_Write_Reg(fd, 0x02, (uint16_t)0x016F);//0x006F | 0x0100);  //LOUT1 Volume Set
	WM8960_Write_Reg(fd, 0x03, (uint16_t)0x016F);//0x006F | 0x0100);  //ROUT1 Volume Set
	
	//Configure SPK_RP and SPK_RN
	WM8960_Write_Reg(fd, 0x28, (uint16_t)0x017F);//0x007F | 0x0100); //Left Speaker Volume
	WM8960_Write_Reg(fd, 0x29, (uint16_t)0x017F);//0x007F | 0x0100); //Right Speaker Volume
	//Enable the OUTPUTS
	WM8960_Write_Reg(fd, 0x31, (uint16_t)0x00F7); //Enable Class D Speaker Outputs
	//Configure DAC volume
	msleep(100);
	WM8960_Write_Reg(fd, 0x0a, (uint16_t)0x01FF);//0x00FF | 0x0100);
	WM8960_Write_Reg(fd, 0x0b, (uint16_t)0x01FF);//0x00FF | 0x0100);

	WM8960_Write_Reg(fd, 0x22, 1<<8 | 1<<7);//1<<8 | 1<<7);
	WM8960_Write_Reg(fd, 0x25, 1<<8 | 1<<7);//1<<8 | 1<<7);
	//Jack Detect
	WM8960_Write_Reg(fd, 0x18, 1<<6 | 0<<5);//1<<6 | 0<<5);
	WM8960_Write_Reg(fd, 0x17, (uint16_t)0x01C3);
	WM8960_Write_Reg(fd, 0x30, (uint16_t)0x0009);//0x000D,0x0005


	//i2si 

	WM8960_Write_Reg(fd, 0x00, 0x003F | 0x0100);//0x003F
	WM8960_Write_Reg(fd, 0x01, 0x003F | 0x0100);//0x003F

	WM8960_Write_Reg(fd, 0x20, 0x0008 | 0x0100);
	WM8960_Write_Reg(fd, 0x21, 0x0000);
	WM8960_Write_Reg(fd, 0x2B, 0x0000);
	WM8960_Write_Reg(fd, 0x2C, 0x0000);
	WM8960_Write_Reg(fd, 0x05, 0x004C);

	WM8960_Write_Reg(fd, 0x15, 0x00C3 | 0x0100);
	WM8960_Write_Reg(fd, 0x16, 0x00C3 | 0x0100);
	WM8960_Write_Reg(fd, 0x17, 0x01C4);
	WM8960_Write_Reg(fd, 0x14, 0x00F9);

	WM8960_Write_Reg(fd, 0x05, 0x044);
	WM8960_Write_Reg(fd, 0x06, 0x0000);

	WM8960_Write_Reg(fd, 0x10, 0x0000);
	WM8960_Write_Reg(fd, 0x31, 0x00F7); 

	return 0;
}

__initcall(reset_wm8960);

