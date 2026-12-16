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
#include <nuttx/wqueue.h>

struct dai_device {
	struct snd_capability cap;
	const char *i2c_dev;
	const char *input1_alias;
	const char *input2_alias;
	int input;
};

static u32 i2c_slave_addr = 0;

/*
 * Some devices do not support rates lower than 44100, remove those
 * low rates from the capability.
 */
#define SND_PCM_RATE_32K48K (SND_PCM_RATE_48000)

#define SND_PCM_RATE_44_1K (SND_PCM_RATE_44100)

static struct dai_device dai_dev = {
	.cap =
		{
			.rates = (SND_PCM_RATE_32K48K | SND_PCM_RATE_44_1K),
			.formats = (SND_PCM_FMTBIT_S16_LE | SND_PCM_FMTBIT_S24_LE | SND_PCM_FMTBIT_S32_LE),
		},
};

#define SND_IN 1
#define SND_OUT 2

static int es_write_reg(int fd, uint8_t slave_addr, uint8_t reg_addr, uint8_t data)
{
	int ret = 0;
	uint8_t wdata[2] = {0,0};
	wdata[0] = reg_addr;
	wdata[1] = data;
	struct i2c_transfer_s xfer = {0};
	struct i2c_msg_s i2c_msg = {0};

	i2c_msg.addr = slave_addr;
	i2c_msg.flags = 0x0;
	i2c_msg.buffer = wdata;
	i2c_msg.length = 2;

	xfer.msgc = 1;
	xfer.msgv = &i2c_msg;

	ret = ioctl(fd,I2CIOC_TRANSFER,&xfer);
	if (ret < 0) {
		printf ("i2c write failed\n");
	}
	return ret;
}

static int es_read_reg(int fd, uint8_t slave_addr, uint8_t *data)
{
	int ret = 0;

	struct i2c_transfer_s xfer;
	struct i2c_msg_s i2c_msg[2] = {0};

	i2c_msg[0].addr = slave_addr;
	i2c_msg[0].buffer = &data[0];
	i2c_msg[0].flags = 0;
	i2c_msg[0].length = 1;

	i2c_msg[1].addr = slave_addr;
	i2c_msg[1].buffer = &data[1];
	i2c_msg[1].flags = 1;
	i2c_msg[1].length = 1;

	xfer.msgv = i2c_msg;
	xfer.msgc = 2;

	ret = ioctl(fd,I2CIOC_TRANSFER,&xfer);
	if (ret < 0) {
		printf ("i2c read failed\n");
	}

	return ret;
}

static int acm8623_Write_Reg(int fd, uint8_t reg_addr, uint8_t pdata)
{
	uint8_t slave_addr = 0xc;
	if(i2c_slave_addr != 0){
		slave_addr = (uint8_t)i2c_slave_addr;
	}
	return es_write_reg(fd, slave_addr, reg_addr, pdata);
}

static int acm8623_read_Reg(int fd, uint8_t *pdata)
{
	uint8_t slave_addr = 0xc;
	if(i2c_slave_addr != 0){
		slave_addr = (uint8_t)i2c_slave_addr;
	}
	return es_read_reg(fd, slave_addr, pdata);
}

static uint8_t read_data[2] = {0};

static int acm8623_i2c_config_is_right(int fd, uint8_t chip_addr, uint8_t val)
{
	int ret;

	read_data[0] = chip_addr;
	ret = acm8623_read_Reg(fd, &read_data[0]);

	if (read_data[1] != val || ret < 0) {
		printf("ACM8623_Write_Reg 0x%x error\n", chip_addr);
	} else {
		printf("ACM8623_Write_Reg chip_addr 0x%x: val 0x%x is right\n", chip_addr, val);
	}

	return ret;
}


static int do_not_cfg = 0;
static int acm8623_dai_hw_params(struct snd_soc_dai *dai, struct snd_pcm_params *params)
{
	return 0;
}

static int acm8623_dai_trigger(struct snd_soc_dai *dai, unsigned int cmd)
{
	return 0;
}

static int acm8623_dai_ioctl(struct snd_soc_dai *dai, unsigned int cmd, void *arg)
{
	return 0;
}

static int acm8623_dai_get_capability(struct snd_soc_dai *dai,
				   struct snd_capability *cap)
{
	struct dai_device *dev = dai->priv;

	memcpy(cap, &dev->cap, sizeof(*cap));

	return 0;
}

static int acm8623_dai_hw_free(struct snd_soc_dai *dai)
{
	return 0;
}

static struct snd_soc_dai_driver acm8623_dai_driver = {
	.hw_params = acm8623_dai_hw_params,
	.trigger = acm8623_dai_trigger,
	.ioctl = acm8623_dai_ioctl,
	.get_capability = acm8623_dai_get_capability,
	.hw_free = acm8623_dai_hw_free,
};

static struct snd_soc_dai acm8623_for_i2so_dai = {
	.name = "acm8623-for-i2so-dai",
	.driver = &acm8623_dai_driver,
	.priv = &dai_dev,
};

int acm8623_dai_init(void)
{
	int np;
	const char *status;
	dai_dev.i2c_dev = NULL;
	printf("enter acm8623_dai_init\n");
	np = fdt_node_probe_by_path("/hcrtos/acm8623");
	if (np < 0) {
		return 0;
	}

	if (!fdt_get_property_string_index(np, "status", 0, &status) &&
		!strcmp(status, "disabled")) {
		return 0;
	}

	if (fdt_get_property_string_index(np, "i2c-devpath", 0, &(dai_dev.i2c_dev))) {
		return 0;
	}
	snd_soc_register_dai(&acm8623_for_i2so_dai);

	return 0;
}

const uint8_t ACM86VolTable[] =
{
/* 0.0db; Reg value:*/   0x08, 0x00, 0x00, 0x00, 
/*-2.5db; Reg value:*/   0x05, 0xff, 0xc8, 0x89, 
/*-5.5db; Reg value:*/   0x04, 0x3f, 0x40, 0x58, 
/*-8.0db; Reg value:*/	 0x03, 0x2f, 0x52, 0xd0, 
/*-10.5db; Reg value:*/  0x02, 0x63, 0x68, 0x07, 
/*-13.5db; Reg value:*/  0x01, 0xb0, 0xd7, 0xb2, 
/*-16.0db; Reg value:*/  0x01, 0x44, 0x96, 0x0c, 
/*-18.5db; Reg value:*/  0x00, 0xf3, 0x67, 0xbf, 
/*-21.5db; Reg value:*/  0x00, 0xac, 0x51, 0x56, 
/*-24.0db; Reg value:*/  0x00, 0x81, 0x38, 0x56, 
/*-26.5db; Reg value:*/  0x00, 0x60, 0xe6, 0xc1, 
/*-30.5db; Reg value:*/  0x00, 0x3d, 0x24, 0x01, 
/*-34.5db; Reg value:*/  0x00, 0x26, 0x93, 0xbf, 
/*-44.5db; Reg value:*/  0x00, 0x0c, 0x32, 0xfc, 
/*-52.5db; Reg value:*/  0x00, 0x04, 0xdb, 0x48, 
/*-58.5db; Reg value:*/  0x00, 0x02, 0x6f, 0x1e, 
/*-109.5db; Reg value:*/ 0x00, 0x00, 0x01, 0xc2, 
};      


static int volumeControl(int argc, char *argv[])
{
	(void)argc;
	(void)argv;
	int fd = -1;
	if (argc < 2) {
		return -1;
	}
	int vol = atoi(argv[1]);
	if(vol > 16)
		vol = 16;   

	fd= open(dai_dev.i2c_dev, O_RDWR);
	if (fd < 0) {
		printf("ACM86238 i2c open error\n");
		return -1;
	}
	acm8623_Write_Reg(fd,0x00,0x05);
	acm8623_i2c_config_is_right(fd,0x00,0x05);
	acm8623_Write_Reg(fd,0xc0,ACM86VolTable[4*(16-vol)+0]);
	acm8623_Write_Reg(fd,0xc1,ACM86VolTable[4*(16-vol)+1]);
	acm8623_Write_Reg(fd,0xc2,ACM86VolTable[4*(16-vol)+2]);
	acm8623_Write_Reg(fd,0xc3,ACM86VolTable[4*(16-vol)+3]);

	acm8623_Write_Reg(fd,0x00,0x05);
	acm8623_Write_Reg(fd,0xc4,ACM86VolTable[4*(16-vol)+0]);
	acm8623_Write_Reg(fd,0xc5,ACM86VolTable[4*(16-vol)+1]);
	acm8623_Write_Reg(fd,0xc6,ACM86VolTable[4*(16-vol)+2]);
	acm8623_Write_Reg(fd,0xc7,ACM86VolTable[4*(16-vol)+3]);
	close (fd);
	return 0;
}

CONSOLE_CMD(volumeControl, NULL, volumeControl, CONSOLE_CMD_MODE_SELF,
	"volumeControl 15")

#include <kernel/module.h>
static int reset_acm8623(void)
{
	//open clock;
	struct snd_pcm_params params = {0};
	int fd;

	if (!dai_dev.i2c_dev) {
		return 0;
	}

	fd = open("/dev/sndC0i2so", O_WRONLY);
	if (fd < 0)
		return 0;

	do_not_cfg = 1;
	printf("enter reset_acm8623\n");

	params.channels = 2;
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

	do_not_cfg = 0;

	//open acm8623's dac & adc
	fd = open(dai_dev.i2c_dev, O_RDWR);
	if (fd < 0) {
		printf("ACM86238 i2c open error\n");
		return -1;
	}
	printf("ACM8623 open %s ok\n", dai_dev.i2c_dev);

	/*set i2c config timeout: us*/
	ioctl(fd,I2CIOC_TIMEOUT,100);

	acm8623_Write_Reg(fd, 0x00, 0x00);//LI, anolog mute
	acm8623_i2c_config_is_right(fd, 0x00, 0x00);
	acm8623_Write_Reg(fd, 0x04, 0x00);//LI, anolog mute
	acm8623_i2c_config_is_right(fd, 0x04, 0x00);
	acm8623_Write_Reg(fd, 0xfc, 0x86);//LI, anolog mute
	acm8623_Write_Reg(fd, 0xfd, 0x22);//LI, anolog mute
	acm8623_Write_Reg(fd, 0xfe, 0x25);//LI, anolog mute
	acm8623_Write_Reg(fd, 0x00, 0x00);//LI, anolog mute
	acm8623_Write_Reg(fd, 0x00, 0x00);//LI, anolog mute
	acm8623_Write_Reg(fd, 0x00, 0x00);//LI, anolog mute
	acm8623_Write_Reg(fd, 0x00, 0x00);//LI, anolog mute
	acm8623_Write_Reg(fd, 0x00, 0x00);//LI, anolog mute
	msleep(10);


	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x04, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	//input mixer
	acm8623_Write_Reg(fd, 0x00, 0x05 );
	acm8623_Write_Reg(fd, 0xb0, 0xf8 );
	acm8623_Write_Reg(fd, 0xb1, 0x00 );
	acm8623_Write_Reg(fd, 0xb2, 0x00 );
	acm8623_Write_Reg(fd, 0xb3, 0x00 );
	acm8623_Write_Reg(fd, 0xb4, 0x00 );
	acm8623_Write_Reg(fd, 0xb5, 0x00 );
	acm8623_Write_Reg(fd, 0xb6, 0x00 );
	acm8623_Write_Reg(fd, 0xb7, 0x00 );
	acm8623_Write_Reg(fd, 0xb8, 0x00 );
	acm8623_Write_Reg(fd, 0xb9, 0x00 );
	acm8623_Write_Reg(fd, 0xba, 0x00 );
	acm8623_Write_Reg(fd, 0xbb, 0x00 );
	acm8623_Write_Reg(fd, 0xbc, 0xf8 );
	acm8623_Write_Reg(fd, 0xbd, 0x00 );
	acm8623_Write_Reg(fd, 0xbe, 0x00 );
	acm8623_Write_Reg(fd, 0xbf, 0x00 );
	//EQ
	//EQ1 - left; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x00, 0x04 );
	acm8623_Write_Reg(fd, 0x18, 0x08 );
	acm8623_Write_Reg(fd, 0x19, 0x00 );
	acm8623_Write_Reg(fd, 0x1a, 0x00 );
	acm8623_Write_Reg(fd, 0x1b, 0x00 );
	acm8623_Write_Reg(fd, 0x1c, 0x00 );
	acm8623_Write_Reg(fd, 0x1d, 0x00 );
	acm8623_Write_Reg(fd, 0x1e, 0x00 );
	acm8623_Write_Reg(fd, 0x1f, 0x00 );
	acm8623_Write_Reg(fd, 0x20, 0x00 );
	acm8623_Write_Reg(fd, 0x21, 0x00 );
	acm8623_Write_Reg(fd, 0x22, 0x00 );
	acm8623_Write_Reg(fd, 0x23, 0x00 );
	acm8623_Write_Reg(fd, 0x24, 0x00 );
	acm8623_Write_Reg(fd, 0x25, 0x00 );
	acm8623_Write_Reg(fd, 0x26, 0x00 );
	acm8623_Write_Reg(fd, 0x27, 0x00 );
	acm8623_Write_Reg(fd, 0x28, 0x00 );
	acm8623_Write_Reg(fd, 0x29, 0x00 );
	acm8623_Write_Reg(fd, 0x2a, 0x00 );
	acm8623_Write_Reg(fd, 0x2b, 0x00 );
	//EQ2 - left; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x2c, 0x08 );
	acm8623_Write_Reg(fd, 0x2d, 0x00 );
	acm8623_Write_Reg(fd, 0x2e, 0x00 );
	acm8623_Write_Reg(fd, 0x2f, 0x00 );
	acm8623_Write_Reg(fd, 0x30, 0x00 );
	acm8623_Write_Reg(fd, 0x31, 0x00 );
	acm8623_Write_Reg(fd, 0x32, 0x00 );
	acm8623_Write_Reg(fd, 0x33, 0x00 );
	acm8623_Write_Reg(fd, 0x34, 0x00 );
	acm8623_Write_Reg(fd, 0x35, 0x00 );
	acm8623_Write_Reg(fd, 0x36, 0x00 );
	acm8623_Write_Reg(fd, 0x37, 0x00 );
	acm8623_Write_Reg(fd, 0x38, 0x00 );
	acm8623_Write_Reg(fd, 0x39, 0x00 );
	acm8623_Write_Reg(fd, 0x3a, 0x00 );
	acm8623_Write_Reg(fd, 0x3b, 0x00 );
	acm8623_Write_Reg(fd, 0x3c, 0x00 );
	acm8623_Write_Reg(fd, 0x3d, 0x00 );
	acm8623_Write_Reg(fd, 0x3e, 0x00 );
	acm8623_Write_Reg(fd, 0x3f, 0x00 );
	//EQ3 - left; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x40, 0x08 );
	acm8623_Write_Reg(fd, 0x41, 0x00 );
	acm8623_Write_Reg(fd, 0x42, 0x00 );
	acm8623_Write_Reg(fd, 0x43, 0x00 );
	acm8623_Write_Reg(fd, 0x44, 0x00 );
	acm8623_Write_Reg(fd, 0x45, 0x00 );
	acm8623_Write_Reg(fd, 0x46, 0x00 );
	acm8623_Write_Reg(fd, 0x47, 0x00 );
	acm8623_Write_Reg(fd, 0x48, 0x00 );
	acm8623_Write_Reg(fd, 0x49, 0x00 );
	acm8623_Write_Reg(fd, 0x4a, 0x00 );
	acm8623_Write_Reg(fd, 0x4b, 0x00 );
	acm8623_Write_Reg(fd, 0x4c, 0x00 );
	acm8623_Write_Reg(fd, 0x4d, 0x00 );
	acm8623_Write_Reg(fd, 0x4e, 0x00 );
	acm8623_Write_Reg(fd, 0x4f, 0x00 );
	acm8623_Write_Reg(fd, 0x50, 0x00 );
	acm8623_Write_Reg(fd, 0x51, 0x00 );
	acm8623_Write_Reg(fd, 0x52, 0x00 );
	acm8623_Write_Reg(fd, 0x53, 0x00 );
	//EQ4 - left; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x54, 0x08 );
	acm8623_Write_Reg(fd, 0x55, 0x00 );
	acm8623_Write_Reg(fd, 0x56, 0x00 );
	acm8623_Write_Reg(fd, 0x57, 0x00 );
	acm8623_Write_Reg(fd, 0x58, 0x00 );
	acm8623_Write_Reg(fd, 0x59, 0x00 );
	acm8623_Write_Reg(fd, 0x5a, 0x00 );
	acm8623_Write_Reg(fd, 0x5b, 0x00 );
	acm8623_Write_Reg(fd, 0x5c, 0x00 );
	acm8623_Write_Reg(fd, 0x5d, 0x00 );
	acm8623_Write_Reg(fd, 0x5e, 0x00 );
	acm8623_Write_Reg(fd, 0x5f, 0x00 );
	acm8623_Write_Reg(fd, 0x60, 0x00 );
	acm8623_Write_Reg(fd, 0x61, 0x00 );
	acm8623_Write_Reg(fd, 0x62, 0x00 );
	acm8623_Write_Reg(fd, 0x63, 0x00 );
	acm8623_Write_Reg(fd, 0x64, 0x00 );
	acm8623_Write_Reg(fd, 0x65, 0x00 );
	acm8623_Write_Reg(fd, 0x66, 0x00 );
	acm8623_Write_Reg(fd, 0x67, 0x00 );
	//EQ5 - left; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x68, 0x08 );
	acm8623_Write_Reg(fd, 0x69, 0x00 );
	acm8623_Write_Reg(fd, 0x6a, 0x00 );
	acm8623_Write_Reg(fd, 0x6b, 0x00 );
	acm8623_Write_Reg(fd, 0x6c, 0x00 );
	acm8623_Write_Reg(fd, 0x6d, 0x00 );
	acm8623_Write_Reg(fd, 0x6e, 0x00 );
	acm8623_Write_Reg(fd, 0x6f, 0x00 );
	acm8623_Write_Reg(fd, 0x70, 0x00 );
	acm8623_Write_Reg(fd, 0x71, 0x00 );
	acm8623_Write_Reg(fd, 0x72, 0x00 );
	acm8623_Write_Reg(fd, 0x73, 0x00 );
	acm8623_Write_Reg(fd, 0x74, 0x00 );
	acm8623_Write_Reg(fd, 0x75, 0x00 );
	acm8623_Write_Reg(fd, 0x76, 0x00 );
	acm8623_Write_Reg(fd, 0x77, 0x00 );
	acm8623_Write_Reg(fd, 0x78, 0x00 );
	acm8623_Write_Reg(fd, 0x79, 0x00 );
	acm8623_Write_Reg(fd, 0x7a, 0x00 );
	acm8623_Write_Reg(fd, 0x7b, 0x00 );
	//EQ6 - left; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x7c, 0x08 );
	acm8623_Write_Reg(fd, 0x7d, 0x00 );
	acm8623_Write_Reg(fd, 0x7e, 0x00 );
	acm8623_Write_Reg(fd, 0x7f, 0x00 );
	acm8623_Write_Reg(fd, 0x80, 0x00 );
	acm8623_Write_Reg(fd, 0x81, 0x00 );
	acm8623_Write_Reg(fd, 0x82, 0x00 );
	acm8623_Write_Reg(fd, 0x83, 0x00 );
	acm8623_Write_Reg(fd, 0x84, 0x00 );
	acm8623_Write_Reg(fd, 0x85, 0x00 );
	acm8623_Write_Reg(fd, 0x86, 0x00 );
	acm8623_Write_Reg(fd, 0x87, 0x00 );
	acm8623_Write_Reg(fd, 0x88, 0x00 );
	acm8623_Write_Reg(fd, 0x89, 0x00 );
	acm8623_Write_Reg(fd, 0x8a, 0x00 );
	acm8623_Write_Reg(fd, 0x8b, 0x00 );
	acm8623_Write_Reg(fd, 0x8c, 0x00 );
	acm8623_Write_Reg(fd, 0x8d, 0x00 );
	acm8623_Write_Reg(fd, 0x8e, 0x00 );
	acm8623_Write_Reg(fd, 0x8f, 0x00 );
	//EQ7 - left; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x90, 0x08 );
	acm8623_Write_Reg(fd, 0x91, 0x00 );
	acm8623_Write_Reg(fd, 0x92, 0x00 );
	acm8623_Write_Reg(fd, 0x93, 0x00 );
	acm8623_Write_Reg(fd, 0x94, 0x00 );
	acm8623_Write_Reg(fd, 0x95, 0x00 );
	acm8623_Write_Reg(fd, 0x96, 0x00 );
	acm8623_Write_Reg(fd, 0x97, 0x00 );
	acm8623_Write_Reg(fd, 0x98, 0x00 );
	acm8623_Write_Reg(fd, 0x99, 0x00 );
	acm8623_Write_Reg(fd, 0x9a, 0x00 );
	acm8623_Write_Reg(fd, 0x9b, 0x00 );
	acm8623_Write_Reg(fd, 0x9c, 0x00 );
	acm8623_Write_Reg(fd, 0x9d, 0x00 );
	acm8623_Write_Reg(fd, 0x9e, 0x00 );
	acm8623_Write_Reg(fd, 0x9f, 0x00 );
	acm8623_Write_Reg(fd, 0xa0, 0x00 );
	acm8623_Write_Reg(fd, 0xa1, 0x00 );


	acm8623_Write_Reg(fd, 0xa2, 0x00 );
	acm8623_Write_Reg(fd, 0xa3, 0x00 );
	//EQ8 - left; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0xa4, 0x08 );
	acm8623_Write_Reg(fd, 0xa5, 0x00 );
	acm8623_Write_Reg(fd, 0xa6, 0x00 );
	acm8623_Write_Reg(fd, 0xa7, 0x00 );
	acm8623_Write_Reg(fd, 0xa8, 0x00 );
	acm8623_Write_Reg(fd, 0xa9, 0x00 );
	acm8623_Write_Reg(fd, 0xaa, 0x00 );
	acm8623_Write_Reg(fd, 0xab, 0x00 );
	acm8623_Write_Reg(fd, 0xac, 0x00 );
	acm8623_Write_Reg(fd, 0xad, 0x00 );
	acm8623_Write_Reg(fd, 0xae, 0x00 );
	acm8623_Write_Reg(fd, 0xaf, 0x00 );
	acm8623_Write_Reg(fd, 0xb0, 0x00 );
	acm8623_Write_Reg(fd, 0xb1, 0x00 );
	acm8623_Write_Reg(fd, 0xb2, 0x00 );
	acm8623_Write_Reg(fd, 0xb3, 0x00 );
	acm8623_Write_Reg(fd, 0xb4, 0x00 );
	acm8623_Write_Reg(fd, 0xb5, 0x00 );
	acm8623_Write_Reg(fd, 0xb6, 0x00 );
	acm8623_Write_Reg(fd, 0xb7, 0x00 );
	//EQ9 - left; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0xb8, 0x08 );
	acm8623_Write_Reg(fd, 0xb9, 0x00 );
	acm8623_Write_Reg(fd, 0xba, 0x00 );
	acm8623_Write_Reg(fd, 0xbb, 0x00 );
	acm8623_Write_Reg(fd, 0xbc, 0x00 );
	acm8623_Write_Reg(fd, 0xbd, 0x00 );
	acm8623_Write_Reg(fd, 0xbe, 0x00 );
	acm8623_Write_Reg(fd, 0xbf, 0x00 );
	acm8623_Write_Reg(fd, 0xc0, 0x00 );
	acm8623_Write_Reg(fd, 0xc1, 0x00 );
	acm8623_Write_Reg(fd, 0xc2, 0x00 );
	acm8623_Write_Reg(fd, 0xc3, 0x00 );
	acm8623_Write_Reg(fd, 0xc4, 0x00 );
	acm8623_Write_Reg(fd, 0xc5, 0x00 );
	acm8623_Write_Reg(fd, 0xc6, 0x00 );
	acm8623_Write_Reg(fd, 0xc7, 0x00 );
	acm8623_Write_Reg(fd, 0xc8, 0x00 );
	acm8623_Write_Reg(fd, 0xc9, 0x00 );
	acm8623_Write_Reg(fd, 0xca, 0x00 );
	acm8623_Write_Reg(fd, 0xcb, 0x00 );
	//EQ10 - left; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0xcc, 0x08 );
	acm8623_Write_Reg(fd, 0xcd, 0x00 );
	acm8623_Write_Reg(fd, 0xce, 0x00 );
	acm8623_Write_Reg(fd, 0xcf, 0x00 );
	acm8623_Write_Reg(fd, 0xd0, 0x00 );
	acm8623_Write_Reg(fd, 0xd1, 0x00 );
	acm8623_Write_Reg(fd, 0xd2, 0x00 );
	acm8623_Write_Reg(fd, 0xd3, 0x00 );
	acm8623_Write_Reg(fd, 0xd4, 0x00 );
	acm8623_Write_Reg(fd, 0xd5, 0x00 );
	acm8623_Write_Reg(fd, 0xd6, 0x00 );
	acm8623_Write_Reg(fd, 0xd7, 0x00 );
	acm8623_Write_Reg(fd, 0xd8, 0x00 );
	acm8623_Write_Reg(fd, 0xd9, 0x00 );
	acm8623_Write_Reg(fd, 0xda, 0x00 );
	acm8623_Write_Reg(fd, 0xdb, 0x00 );
	acm8623_Write_Reg(fd, 0xdc, 0x00 );
	acm8623_Write_Reg(fd, 0xdd, 0x00 );
	acm8623_Write_Reg(fd, 0xde, 0x00 );
	acm8623_Write_Reg(fd, 0xdf, 0x00 );
	//EQ1 - right; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0xe0, 0x08 );
	acm8623_Write_Reg(fd, 0xe1, 0x00 );
	acm8623_Write_Reg(fd, 0xe2, 0x00 );
	acm8623_Write_Reg(fd, 0xe3, 0x00 );
	acm8623_Write_Reg(fd, 0xe4, 0x00 );
	acm8623_Write_Reg(fd, 0xe5, 0x00 );
	acm8623_Write_Reg(fd, 0xe6, 0x00 );
	acm8623_Write_Reg(fd, 0xe7, 0x00 );
	acm8623_Write_Reg(fd, 0xe8, 0x00 );
	acm8623_Write_Reg(fd, 0xe9, 0x00 );
	acm8623_Write_Reg(fd, 0xea, 0x00 );
	acm8623_Write_Reg(fd, 0xeb, 0x00 );
	acm8623_Write_Reg(fd, 0xec, 0x00 );
	acm8623_Write_Reg(fd, 0xed, 0x00 );
	acm8623_Write_Reg(fd, 0xee, 0x00 );
	acm8623_Write_Reg(fd, 0xef, 0x00 );
	acm8623_Write_Reg(fd, 0xf0, 0x00 );
	acm8623_Write_Reg(fd, 0xf1, 0x00 );
	acm8623_Write_Reg(fd, 0xf2, 0x00 );
	acm8623_Write_Reg(fd, 0xf3, 0x00 );
	//EQ2 - right; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0xf4, 0x08 );
	acm8623_Write_Reg(fd, 0xf5, 0x00 );
	acm8623_Write_Reg(fd, 0xf6, 0x00 );
	acm8623_Write_Reg(fd, 0xf7, 0x00 );
	acm8623_Write_Reg(fd, 0xf8, 0x00 );
	acm8623_Write_Reg(fd, 0xf9, 0x00 );
	acm8623_Write_Reg(fd, 0xfa, 0x00 );
	acm8623_Write_Reg(fd, 0xfb, 0x00 );
	acm8623_Write_Reg(fd, 0xfc, 0x00 );
	acm8623_Write_Reg(fd, 0xfd, 0x00 );
	acm8623_Write_Reg(fd, 0xfe, 0x00 );
	acm8623_Write_Reg(fd, 0xff, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x05 );
	acm8623_Write_Reg(fd, 0x04, 0x00 );
	acm8623_Write_Reg(fd, 0x05, 0x00 );
	acm8623_Write_Reg(fd, 0x06, 0x00 );
	acm8623_Write_Reg(fd, 0x07, 0x00 );
	acm8623_Write_Reg(fd, 0x08, 0x00 );
	acm8623_Write_Reg(fd, 0x09, 0x00 );
	acm8623_Write_Reg(fd, 0x0a, 0x00 );
	acm8623_Write_Reg(fd, 0x0b, 0x00 );
	//EQ3 - right; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x0c, 0x08 );
	acm8623_Write_Reg(fd, 0x0d, 0x00 );
	acm8623_Write_Reg(fd, 0x0e, 0x00 );
	acm8623_Write_Reg(fd, 0x0f, 0x00 );
	acm8623_Write_Reg(fd, 0x10, 0x00 );
	acm8623_Write_Reg(fd, 0x11, 0x00 );
	acm8623_Write_Reg(fd, 0x12, 0x00 );
	acm8623_Write_Reg(fd, 0x13, 0x00 );
	acm8623_Write_Reg(fd, 0x14, 0x00 );
	acm8623_Write_Reg(fd, 0x15, 0x00 );
	acm8623_Write_Reg(fd, 0x16, 0x00 );
	acm8623_Write_Reg(fd, 0x17, 0x00 );
	acm8623_Write_Reg(fd, 0x18, 0x00 );
	acm8623_Write_Reg(fd, 0x19, 0x00 );
	acm8623_Write_Reg(fd, 0x1a, 0x00 );
	acm8623_Write_Reg(fd, 0x1b, 0x00 );
	acm8623_Write_Reg(fd, 0x1c, 0x00 );
	acm8623_Write_Reg(fd, 0x1d, 0x00 );
	acm8623_Write_Reg(fd, 0x1e, 0x00 );
	acm8623_Write_Reg(fd, 0x1f, 0x00 );
	//EQ4 - right; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x20, 0x08 );
	acm8623_Write_Reg(fd, 0x21, 0x00 );
	acm8623_Write_Reg(fd, 0x22, 0x00 );
	acm8623_Write_Reg(fd, 0x23, 0x00 );
	acm8623_Write_Reg(fd, 0x24, 0x00 );
	acm8623_Write_Reg(fd, 0x25, 0x00 );
	acm8623_Write_Reg(fd, 0x26, 0x00 );
	acm8623_Write_Reg(fd, 0x27, 0x00 );
	acm8623_Write_Reg(fd, 0x28, 0x00 );
	acm8623_Write_Reg(fd, 0x29, 0x00 );
	acm8623_Write_Reg(fd, 0x2a, 0x00 );
	acm8623_Write_Reg(fd, 0x2b, 0x00 );
	acm8623_Write_Reg(fd, 0x2c, 0x00 );
	acm8623_Write_Reg(fd, 0x2d, 0x00 );
	acm8623_Write_Reg(fd, 0x2e, 0x00 );
	acm8623_Write_Reg(fd, 0x2f, 0x00 );
	acm8623_Write_Reg(fd, 0x30, 0x00 );
	acm8623_Write_Reg(fd, 0x31, 0x00 );
	acm8623_Write_Reg(fd, 0x32, 0x00 );
	acm8623_Write_Reg(fd, 0x33, 0x00 );
	//EQ5 - right; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x34, 0x08 );
	acm8623_Write_Reg(fd, 0x35, 0x00 );
	acm8623_Write_Reg(fd, 0x36, 0x00 );
	acm8623_Write_Reg(fd, 0x37, 0x00 );
	acm8623_Write_Reg(fd, 0x38, 0x00 );
	acm8623_Write_Reg(fd, 0x39, 0x00 );
	acm8623_Write_Reg(fd, 0x3a, 0x00 );
	acm8623_Write_Reg(fd, 0x3b, 0x00 );
	acm8623_Write_Reg(fd, 0x3c, 0x00 );
	acm8623_Write_Reg(fd, 0x3d, 0x00 );
	acm8623_Write_Reg(fd, 0x3e, 0x00 );
	acm8623_Write_Reg(fd, 0x3f, 0x00 );
	acm8623_Write_Reg(fd, 0x40, 0x00 );
	acm8623_Write_Reg(fd, 0x41, 0x00 );
	acm8623_Write_Reg(fd, 0x42, 0x00 );
	acm8623_Write_Reg(fd, 0x43, 0x00 );
	acm8623_Write_Reg(fd, 0x44, 0x00 );
	acm8623_Write_Reg(fd, 0x45, 0x00 );
	acm8623_Write_Reg(fd, 0x46, 0x00 );
	acm8623_Write_Reg(fd, 0x47, 0x00 );
	//EQ6 - right; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x48, 0x08 );
	acm8623_Write_Reg(fd, 0x49, 0x00 );
	acm8623_Write_Reg(fd, 0x4a, 0x00 );
	acm8623_Write_Reg(fd, 0x4b, 0x00 );
	acm8623_Write_Reg(fd, 0x4c, 0x00 );
	acm8623_Write_Reg(fd, 0x4d, 0x00 );
	acm8623_Write_Reg(fd, 0x4e, 0x00 );
	acm8623_Write_Reg(fd, 0x4f, 0x00 );
	acm8623_Write_Reg(fd, 0x50, 0x00 );
	acm8623_Write_Reg(fd, 0x51, 0x00 );
	acm8623_Write_Reg(fd, 0x52, 0x00 );
	acm8623_Write_Reg(fd, 0x53, 0x00 );
	acm8623_Write_Reg(fd, 0x54, 0x00 );
	acm8623_Write_Reg(fd, 0x55, 0x00 );
	acm8623_Write_Reg(fd, 0x56, 0x00 );
	acm8623_Write_Reg(fd, 0x57, 0x00 );
	acm8623_Write_Reg(fd, 0x58, 0x00 );
	acm8623_Write_Reg(fd, 0x59, 0x00 );
	acm8623_Write_Reg(fd, 0x5a, 0x00 );
	acm8623_Write_Reg(fd, 0x5b, 0x00 );
	//EQ7 - right; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x5c, 0x08 );
	acm8623_Write_Reg(fd, 0x5d, 0x00 );
	acm8623_Write_Reg(fd, 0x5e, 0x00 );
	acm8623_Write_Reg(fd, 0x5f, 0x00 );
	acm8623_Write_Reg(fd, 0x60, 0x00 );
	acm8623_Write_Reg(fd, 0x61, 0x00 );
	acm8623_Write_Reg(fd, 0x62, 0x00 );
	acm8623_Write_Reg(fd, 0x63, 0x00 );
	acm8623_Write_Reg(fd, 0x64, 0x00 );
	acm8623_Write_Reg(fd, 0x65, 0x00 );
	acm8623_Write_Reg(fd, 0x66, 0x00 );
	acm8623_Write_Reg(fd, 0x67, 0x00 );
	acm8623_Write_Reg(fd, 0x68, 0x00 );
	acm8623_Write_Reg(fd, 0x69, 0x00 );
	acm8623_Write_Reg(fd, 0x6a, 0x00 );
	acm8623_Write_Reg(fd, 0x6b, 0x00 );
	acm8623_Write_Reg(fd, 0x6c, 0x00 );
	acm8623_Write_Reg(fd, 0x6d, 0x00 );
	acm8623_Write_Reg(fd, 0x6e, 0x00 );
	acm8623_Write_Reg(fd, 0x6f, 0x00 );
	//EQ8 - right; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x70, 0x08 );
	acm8623_Write_Reg(fd, 0x71, 0x00 );
	acm8623_Write_Reg(fd, 0x72, 0x00 );
	acm8623_Write_Reg(fd, 0x73, 0x00 );
	acm8623_Write_Reg(fd, 0x74, 0x00 );
	acm8623_Write_Reg(fd, 0x75, 0x00 );
	acm8623_Write_Reg(fd, 0x76, 0x00 );
	acm8623_Write_Reg(fd, 0x77, 0x00 );
	acm8623_Write_Reg(fd, 0x78, 0x00 );
	acm8623_Write_Reg(fd, 0x79, 0x00 );
	acm8623_Write_Reg(fd, 0x7a, 0x00 );
	acm8623_Write_Reg(fd, 0x7b, 0x00 );
	acm8623_Write_Reg(fd, 0x7c, 0x00 );
	acm8623_Write_Reg(fd, 0x7d, 0x00 );
	acm8623_Write_Reg(fd, 0x7e, 0x00 );
	acm8623_Write_Reg(fd, 0x7f, 0x00 );
	acm8623_Write_Reg(fd, 0x80, 0x00 );
	acm8623_Write_Reg(fd, 0x81, 0x00 );
	acm8623_Write_Reg(fd, 0x82, 0x00 );
	acm8623_Write_Reg(fd, 0x83, 0x00 );
	//EQ9 - right; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x84, 0x08 );
	acm8623_Write_Reg(fd, 0x85, 0x00 );
	acm8623_Write_Reg(fd, 0x86, 0x00 );
	acm8623_Write_Reg(fd, 0x87, 0x00 );
	acm8623_Write_Reg(fd, 0x88, 0x00 );
	acm8623_Write_Reg(fd, 0x89, 0x00 );
	acm8623_Write_Reg(fd, 0x8a, 0x00 );
	acm8623_Write_Reg(fd, 0x8b, 0x00 );
	acm8623_Write_Reg(fd, 0x8c, 0x00 );
	acm8623_Write_Reg(fd, 0x8d, 0x00 );
	acm8623_Write_Reg(fd, 0x8e, 0x00 );
	acm8623_Write_Reg(fd, 0x8f, 0x00 );
	acm8623_Write_Reg(fd, 0x90, 0x00 );
	acm8623_Write_Reg(fd, 0x91, 0x00 );
	acm8623_Write_Reg(fd, 0x92, 0x00 );
	acm8623_Write_Reg(fd, 0x93, 0x00 );
	acm8623_Write_Reg(fd, 0x94, 0x00 );
	acm8623_Write_Reg(fd, 0x95, 0x00 );
	acm8623_Write_Reg(fd, 0x96, 0x00 );
	acm8623_Write_Reg(fd, 0x97, 0x00 );
	//EQ10 - right; Setting: Type - All Pass; Fc - 1000; Gain - 0.0; Q - 0.707; Bandwidth - 1000
	acm8623_Write_Reg(fd, 0x98, 0x08 );
	acm8623_Write_Reg(fd, 0x99, 0x00 );
	acm8623_Write_Reg(fd, 0x9a, 0x00 );
	acm8623_Write_Reg(fd, 0x9b, 0x00 );
	acm8623_Write_Reg(fd, 0x9c, 0x00 );
	acm8623_Write_Reg(fd, 0x9d, 0x00 );
	acm8623_Write_Reg(fd, 0x9e, 0x00 );
	acm8623_Write_Reg(fd, 0x9f, 0x00 );
	acm8623_Write_Reg(fd, 0xa0, 0x00 );
	acm8623_Write_Reg(fd, 0xa1, 0x00 );
	acm8623_Write_Reg(fd, 0xa2, 0x00 );
	acm8623_Write_Reg(fd, 0xa3, 0x00 );
	acm8623_Write_Reg(fd, 0xa4, 0x00 );
	acm8623_Write_Reg(fd, 0xa5, 0x00 );
	acm8623_Write_Reg(fd, 0xa6, 0x00 );
	acm8623_Write_Reg(fd, 0xa7, 0x00 );
	acm8623_Write_Reg(fd, 0xa8, 0x00 );
	acm8623_Write_Reg(fd, 0xa9, 0x00 );
	acm8623_Write_Reg(fd, 0xaa, 0x00 );
	acm8623_Write_Reg(fd, 0xab, 0x00 );
	//Pre volume
	// Left
	acm8623_Write_Reg(fd, 0xc0, 0x08 );
	acm8623_Write_Reg(fd, 0xc1, 0x00 );
	acm8623_Write_Reg(fd, 0xc2, 0x00 );
	acm8623_Write_Reg(fd, 0xc3, 0x00 );
	acm8623_Write_Reg(fd, 0xc4, 0x08 );
	acm8623_Write_Reg(fd, 0xc5, 0x00 );
	acm8623_Write_Reg(fd, 0xc6, 0x00 );
	acm8623_Write_Reg(fd, 0xc7, 0x00 );
	acm8623_Write_Reg(fd, 0xc8, 0x00 );
	acm8623_Write_Reg(fd, 0xc9, 0xe2 );
	acm8623_Write_Reg(fd, 0xca, 0xc4 );
	acm8623_Write_Reg(fd, 0xcb, 0x6b );
	//DRB
	acm8623_Write_Reg(fd, 0x00, 0x06 );
	acm8623_Write_Reg(fd, 0x38, 0x08 );
	acm8623_Write_Reg(fd, 0x39, 0x00 );
	acm8623_Write_Reg(fd, 0x3a, 0x00 );
	acm8623_Write_Reg(fd, 0x3b, 0x00 );
	acm8623_Write_Reg(fd, 0x3c, 0x00 );
	acm8623_Write_Reg(fd, 0x3d, 0x00 );
	acm8623_Write_Reg(fd, 0x3e, 0x00 );
	acm8623_Write_Reg(fd, 0x3f, 0x00 );
	acm8623_Write_Reg(fd, 0x40, 0x00 );
	acm8623_Write_Reg(fd, 0x41, 0x00 );
	acm8623_Write_Reg(fd, 0x42, 0x00 );
	acm8623_Write_Reg(fd, 0x43, 0x00 );
	acm8623_Write_Reg(fd, 0x44, 0x00 );
	acm8623_Write_Reg(fd, 0x45, 0x00 );
	acm8623_Write_Reg(fd, 0x46, 0x00 );
	acm8623_Write_Reg(fd, 0x47, 0x00 );
	acm8623_Write_Reg(fd, 0x48, 0x00 );
	acm8623_Write_Reg(fd, 0x49, 0x00 );
	acm8623_Write_Reg(fd, 0x4a, 0x00 );
	acm8623_Write_Reg(fd, 0x4b, 0x00 );
	acm8623_Write_Reg(fd, 0xb0, 0x08 );
	acm8623_Write_Reg(fd, 0xb1, 0x00 );
	acm8623_Write_Reg(fd, 0xb2, 0x00 );
	acm8623_Write_Reg(fd, 0xb3, 0x00 );
	acm8623_Write_Reg(fd, 0xb4, 0x00 );
	acm8623_Write_Reg(fd, 0xb5, 0x00 );
	acm8623_Write_Reg(fd, 0xb6, 0x00 );
	acm8623_Write_Reg(fd, 0xb7, 0x00 );
	acm8623_Write_Reg(fd, 0xb8, 0x00 );
	acm8623_Write_Reg(fd, 0xb9, 0x00 );
	acm8623_Write_Reg(fd, 0xba, 0x00 );
	acm8623_Write_Reg(fd, 0xbb, 0x00 );
	acm8623_Write_Reg(fd, 0xbc, 0x00 );
	acm8623_Write_Reg(fd, 0xbd, 0x00 );
	acm8623_Write_Reg(fd, 0xbe, 0x00 );
	acm8623_Write_Reg(fd, 0xbf, 0x00 );
	acm8623_Write_Reg(fd, 0xc0, 0x00 );
	acm8623_Write_Reg(fd, 0xc1, 0x00 );
	acm8623_Write_Reg(fd, 0xc2, 0x00 );
	acm8623_Write_Reg(fd, 0xc3, 0x00 );
	acm8623_Write_Reg(fd, 0x4c, 0x08 );
	acm8623_Write_Reg(fd, 0x4d, 0x00 );
	acm8623_Write_Reg(fd, 0x4e, 0x00 );
	acm8623_Write_Reg(fd, 0x4f, 0x00 );
	acm8623_Write_Reg(fd, 0x50, 0x00 );
	acm8623_Write_Reg(fd, 0x51, 0x00 );
	acm8623_Write_Reg(fd, 0x52, 0x00 );
	acm8623_Write_Reg(fd, 0x53, 0x00 );
	acm8623_Write_Reg(fd, 0x54, 0x00 );
	acm8623_Write_Reg(fd, 0x55, 0x00 );
	acm8623_Write_Reg(fd, 0x56, 0x00 );
	acm8623_Write_Reg(fd, 0x57, 0x00 );
	acm8623_Write_Reg(fd, 0x58, 0x00 );
	acm8623_Write_Reg(fd, 0x59, 0x00 );
	acm8623_Write_Reg(fd, 0x5a, 0x00 );
	acm8623_Write_Reg(fd, 0x5b, 0x00 );
	acm8623_Write_Reg(fd, 0x5c, 0x00 );
	acm8623_Write_Reg(fd, 0x5d, 0x00 );
	acm8623_Write_Reg(fd, 0x5e, 0x00 );
	acm8623_Write_Reg(fd, 0x5f, 0x00 );
	acm8623_Write_Reg(fd, 0xc4, 0x08 );
	acm8623_Write_Reg(fd, 0xc5, 0x00 );
	acm8623_Write_Reg(fd, 0xc6, 0x00 );
	acm8623_Write_Reg(fd, 0xc7, 0x00 );
	acm8623_Write_Reg(fd, 0xc8, 0x00 );
	acm8623_Write_Reg(fd, 0xc9, 0x00 );
	acm8623_Write_Reg(fd, 0xca, 0x00 );
	acm8623_Write_Reg(fd, 0xcb, 0x00 );
	acm8623_Write_Reg(fd, 0xcc, 0x00 );
	acm8623_Write_Reg(fd, 0xcd, 0x00 );
	acm8623_Write_Reg(fd, 0xce, 0x00 );
	acm8623_Write_Reg(fd, 0xcf, 0x00 );
	acm8623_Write_Reg(fd, 0xd0, 0x00 );
	acm8623_Write_Reg(fd, 0xd1, 0x00 );
	acm8623_Write_Reg(fd, 0xd2, 0x00 );
	acm8623_Write_Reg(fd, 0xd3, 0x00 );
	acm8623_Write_Reg(fd, 0xd4, 0x00 );
	acm8623_Write_Reg(fd, 0xd5, 0x00 );
	acm8623_Write_Reg(fd, 0xd6, 0x00 );
	acm8623_Write_Reg(fd, 0xd7, 0x00 );
	acm8623_Write_Reg(fd, 0x10, 0x08 );
	acm8623_Write_Reg(fd, 0x11, 0x00 );
	acm8623_Write_Reg(fd, 0x12, 0x00 );
	acm8623_Write_Reg(fd, 0x13, 0x00 );
	acm8623_Write_Reg(fd, 0x14, 0x00 );
	acm8623_Write_Reg(fd, 0x15, 0x00 );
	acm8623_Write_Reg(fd, 0x16, 0x00 );
	acm8623_Write_Reg(fd, 0x17, 0x00 );
	acm8623_Write_Reg(fd, 0x18, 0x00 );
	acm8623_Write_Reg(fd, 0x19, 0x00 );
	acm8623_Write_Reg(fd, 0x1a, 0x00 );
	acm8623_Write_Reg(fd, 0x1b, 0x00 );
	acm8623_Write_Reg(fd, 0x1c, 0x00 );
	acm8623_Write_Reg(fd, 0x1d, 0x00 );
	acm8623_Write_Reg(fd, 0x1e, 0x00 );
	acm8623_Write_Reg(fd, 0x1f, 0x00 );
	acm8623_Write_Reg(fd, 0x20, 0x00 );
	acm8623_Write_Reg(fd, 0x21, 0x00 );
	acm8623_Write_Reg(fd, 0x22, 0x00 );
	acm8623_Write_Reg(fd, 0x23, 0x00 );
	acm8623_Write_Reg(fd, 0x88, 0x08 );
	acm8623_Write_Reg(fd, 0x89, 0x00 );
	acm8623_Write_Reg(fd, 0x8a, 0x00 );
	acm8623_Write_Reg(fd, 0x8b, 0x00 );
	acm8623_Write_Reg(fd, 0x8c, 0x00 );
	acm8623_Write_Reg(fd, 0x8d, 0x00 );
	acm8623_Write_Reg(fd, 0x8e, 0x00 );
	acm8623_Write_Reg(fd, 0x8f, 0x00 );
	acm8623_Write_Reg(fd, 0x90, 0x00 );
	acm8623_Write_Reg(fd, 0x91, 0x00 );
	acm8623_Write_Reg(fd, 0x92, 0x00 );
	acm8623_Write_Reg(fd, 0x93, 0x00 );
	acm8623_Write_Reg(fd, 0x94, 0x00 );
	acm8623_Write_Reg(fd, 0x95, 0x00 );
	acm8623_Write_Reg(fd, 0x96, 0x00 );
	acm8623_Write_Reg(fd, 0x97, 0x00 );
	acm8623_Write_Reg(fd, 0x98, 0x00 );
	acm8623_Write_Reg(fd, 0x99, 0x00 );
	acm8623_Write_Reg(fd, 0x9a, 0x00 );
	acm8623_Write_Reg(fd, 0x9b, 0x00 );
	acm8623_Write_Reg(fd, 0x24, 0x08 );
	acm8623_Write_Reg(fd, 0x25, 0x00 );
	acm8623_Write_Reg(fd, 0x26, 0x00 );
	acm8623_Write_Reg(fd, 0x27, 0x00 );
	acm8623_Write_Reg(fd, 0x28, 0x00 );
	acm8623_Write_Reg(fd, 0x29, 0x00 );
	acm8623_Write_Reg(fd, 0x2a, 0x00 );
	acm8623_Write_Reg(fd, 0x2b, 0x00 );
	acm8623_Write_Reg(fd, 0x2c, 0x00 );
	acm8623_Write_Reg(fd, 0x2d, 0x00 );
	acm8623_Write_Reg(fd, 0x2e, 0x00 );
	acm8623_Write_Reg(fd, 0x2f, 0x00 );
	acm8623_Write_Reg(fd, 0x30, 0x00 );
	acm8623_Write_Reg(fd, 0x31, 0x00 );
	acm8623_Write_Reg(fd, 0x32, 0x00 );
	acm8623_Write_Reg(fd, 0x33, 0x00 );
	acm8623_Write_Reg(fd, 0x34, 0x00 );
	acm8623_Write_Reg(fd, 0x35, 0x00 );
	acm8623_Write_Reg(fd, 0x36, 0x00 );
	acm8623_Write_Reg(fd, 0x37, 0x00 );
	acm8623_Write_Reg(fd, 0x9c, 0x08 );
	acm8623_Write_Reg(fd, 0x9d, 0x00 );
	acm8623_Write_Reg(fd, 0x9e, 0x00 );
	acm8623_Write_Reg(fd, 0x9f, 0x00 );
	acm8623_Write_Reg(fd, 0xa0, 0x00 );
	acm8623_Write_Reg(fd, 0xa1, 0x00 );
	acm8623_Write_Reg(fd, 0xa2, 0x00 );
	acm8623_Write_Reg(fd, 0xa3, 0x00 );
	acm8623_Write_Reg(fd, 0xa4, 0x00 );
	acm8623_Write_Reg(fd, 0xa5, 0x00 );
	acm8623_Write_Reg(fd, 0xa6, 0x00 );
	acm8623_Write_Reg(fd, 0xa7, 0x00 );
	acm8623_Write_Reg(fd, 0xa8, 0x00 );
	acm8623_Write_Reg(fd, 0xa9, 0x00 );
	acm8623_Write_Reg(fd, 0xaa, 0x00 );
	acm8623_Write_Reg(fd, 0xab, 0x00 );
	acm8623_Write_Reg(fd, 0xac, 0x00 );
	acm8623_Write_Reg(fd, 0xad, 0x00 );
	acm8623_Write_Reg(fd, 0xae, 0x00 );
	acm8623_Write_Reg(fd, 0xaf, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x05 );
	acm8623_Write_Reg(fd, 0xe4, 0x08 );
	acm8623_Write_Reg(fd, 0xe5, 0x00 );
	acm8623_Write_Reg(fd, 0xe6, 0x00 );
	acm8623_Write_Reg(fd, 0xe7, 0x00 );
	acm8623_Write_Reg(fd, 0xe8, 0x00 );
	acm8623_Write_Reg(fd, 0xe9, 0x00 );
	acm8623_Write_Reg(fd, 0xea, 0x00 );
	acm8623_Write_Reg(fd, 0xeb, 0x00 );
	acm8623_Write_Reg(fd, 0xec, 0x00 );
	acm8623_Write_Reg(fd, 0xed, 0x00 );
	acm8623_Write_Reg(fd, 0xee, 0x00 );
	acm8623_Write_Reg(fd, 0xef, 0x00 );
	acm8623_Write_Reg(fd, 0xf0, 0x00 );
	acm8623_Write_Reg(fd, 0xf1, 0x00 );
	acm8623_Write_Reg(fd, 0xf2, 0x00 );
	acm8623_Write_Reg(fd, 0xf3, 0x00 );
	acm8623_Write_Reg(fd, 0xf4, 0x00 );
	acm8623_Write_Reg(fd, 0xf5, 0x00 );
	acm8623_Write_Reg(fd, 0xf6, 0x00 );
	acm8623_Write_Reg(fd, 0xf7, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x06 );
	acm8623_Write_Reg(fd, 0x60, 0x08 );
	acm8623_Write_Reg(fd, 0x61, 0x00 );
	acm8623_Write_Reg(fd, 0x62, 0x00 );
	acm8623_Write_Reg(fd, 0x63, 0x00 );
	acm8623_Write_Reg(fd, 0x64, 0x00 );
	acm8623_Write_Reg(fd, 0x65, 0x00 );
	acm8623_Write_Reg(fd, 0x66, 0x00 );
	acm8623_Write_Reg(fd, 0x67, 0x00 );
	acm8623_Write_Reg(fd, 0x68, 0x00 );
	acm8623_Write_Reg(fd, 0x69, 0x00 );
	acm8623_Write_Reg(fd, 0x6a, 0x00 );
	acm8623_Write_Reg(fd, 0x6b, 0x00 );
	acm8623_Write_Reg(fd, 0x6c, 0x00 );
	acm8623_Write_Reg(fd, 0x6d, 0x00 );
	acm8623_Write_Reg(fd, 0x6e, 0x00 );
	acm8623_Write_Reg(fd, 0x6f, 0x00 );
	acm8623_Write_Reg(fd, 0x70, 0x00 );
	acm8623_Write_Reg(fd, 0x71, 0x00 );
	acm8623_Write_Reg(fd, 0x72, 0x00 );
	acm8623_Write_Reg(fd, 0x73, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x05 );
	acm8623_Write_Reg(fd, 0xf8, 0x08 );
	acm8623_Write_Reg(fd, 0xf9, 0x00 );
	acm8623_Write_Reg(fd, 0xfa, 0x00 );
	acm8623_Write_Reg(fd, 0xfb, 0x00 );
	acm8623_Write_Reg(fd, 0xfc, 0x00 );
	acm8623_Write_Reg(fd, 0xfd, 0x00 );
	acm8623_Write_Reg(fd, 0xfe, 0x00 );
	acm8623_Write_Reg(fd, 0xff, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x06 );
	acm8623_Write_Reg(fd, 0x04, 0x00 );
	acm8623_Write_Reg(fd, 0x05, 0x00 );
	acm8623_Write_Reg(fd, 0x06, 0x00 );
	acm8623_Write_Reg(fd, 0x07, 0x00 );
	acm8623_Write_Reg(fd, 0x08, 0x00 );
	acm8623_Write_Reg(fd, 0x09, 0x00 );
	acm8623_Write_Reg(fd, 0x0a, 0x00 );
	acm8623_Write_Reg(fd, 0x0b, 0x00 );
	acm8623_Write_Reg(fd, 0x0c, 0x00 );
	acm8623_Write_Reg(fd, 0x0d, 0x00 );
	acm8623_Write_Reg(fd, 0x0e, 0x00 );
	acm8623_Write_Reg(fd, 0x0f, 0x00 );
	acm8623_Write_Reg(fd, 0x74, 0x08 );
	acm8623_Write_Reg(fd, 0x75, 0x00 );
	acm8623_Write_Reg(fd, 0x76, 0x00 );
	acm8623_Write_Reg(fd, 0x77, 0x00 );
	acm8623_Write_Reg(fd, 0x78, 0x00 );
	acm8623_Write_Reg(fd, 0x79, 0x00 );
	acm8623_Write_Reg(fd, 0x7a, 0x00 );
	acm8623_Write_Reg(fd, 0x7b, 0x00 );
	acm8623_Write_Reg(fd, 0x7c, 0x00 );
	acm8623_Write_Reg(fd, 0x7d, 0x00 );
	acm8623_Write_Reg(fd, 0x7e, 0x00 );
	acm8623_Write_Reg(fd, 0x7f, 0x00 );
	acm8623_Write_Reg(fd, 0x80, 0x00 );
	acm8623_Write_Reg(fd, 0x81, 0x00 );
	acm8623_Write_Reg(fd, 0x82, 0x00 );
	acm8623_Write_Reg(fd, 0x83, 0x00 );
	acm8623_Write_Reg(fd, 0x84, 0x00 );
	acm8623_Write_Reg(fd, 0x85, 0x00 );
	acm8623_Write_Reg(fd, 0x86, 0x00 );
	acm8623_Write_Reg(fd, 0x87, 0x00 );
	acm8623_Write_Reg(fd, 0xd8, 0x00 );
	acm8623_Write_Reg(fd, 0xd9, 0x22 );
	acm8623_Write_Reg(fd, 0xda, 0x1d );
	acm8623_Write_Reg(fd, 0xdb, 0x95 );
	acm8623_Write_Reg(fd, 0xdc, 0x04 );
	acm8623_Write_Reg(fd, 0xdd, 0x0c );
	acm8623_Write_Reg(fd, 0xde, 0x37 );
	acm8623_Write_Reg(fd, 0xdf, 0x14 );
	acm8623_Write_Reg(fd, 0xe0, 0x1c );
	acm8623_Write_Reg(fd, 0xe1, 0x1b );
	acm8623_Write_Reg(fd, 0xe2, 0xf0 );
	acm8623_Write_Reg(fd, 0xe3, 0x41 );
	acm8623_Write_Reg(fd, 0xe4, 0x00 );
	acm8623_Write_Reg(fd, 0xe5, 0x22 );
	acm8623_Write_Reg(fd, 0xe6, 0x1d );
	acm8623_Write_Reg(fd, 0xe7, 0x95 );
	//AGL
	acm8623_Write_Reg(fd, 0x00, 0x04 );
	acm8623_Write_Reg(fd, 0x0c, 0x00 );
	acm8623_Write_Reg(fd, 0x0d, 0x01 );
	acm8623_Write_Reg(fd, 0x0e, 0x5d );
	acm8623_Write_Reg(fd, 0x0f, 0x86 );
	acm8623_Write_Reg(fd, 0x08, 0x00 );
	acm8623_Write_Reg(fd, 0x09, 0x46 );
	acm8623_Write_Reg(fd, 0x0a, 0xff );
	acm8623_Write_Reg(fd, 0x0b, 0x51 );
	acm8623_Write_Reg(fd, 0x04, 0x08 );
	acm8623_Write_Reg(fd, 0x05, 0x13 );
	acm8623_Write_Reg(fd, 0x06, 0x85 );
	acm8623_Write_Reg(fd, 0x07, 0x62 );
	acm8623_Write_Reg(fd, 0x10, 0x05 );
	acm8623_Write_Reg(fd, 0x11, 0x39 );
	acm8623_Write_Reg(fd, 0x12, 0x47 );
	acm8623_Write_Reg(fd, 0x13, 0xa6 );
	acm8623_Write_Reg(fd, 0x14, 0x7a );
	acm8623_Write_Reg(fd, 0x15, 0xc6 );
	acm8623_Write_Reg(fd, 0x16, 0xb8 );
	acm8623_Write_Reg(fd, 0x17, 0x5a );
	//Dynamic EQ Coeff
	acm8623_Write_Reg(fd, 0x00, 0x06 );
	acm8623_Write_Reg(fd, 0xec, 0x08 );
	acm8623_Write_Reg(fd, 0xed, 0x00 );
	acm8623_Write_Reg(fd, 0xee, 0x00 );
	acm8623_Write_Reg(fd, 0xef, 0x00 );
	acm8623_Write_Reg(fd, 0xf0, 0x00 );
	acm8623_Write_Reg(fd, 0xf1, 0x00 );
	acm8623_Write_Reg(fd, 0xf2, 0x00 );
	acm8623_Write_Reg(fd, 0xf3, 0x00 );
	acm8623_Write_Reg(fd, 0xf4, 0x00 );
	acm8623_Write_Reg(fd, 0xf5, 0x00 );
	acm8623_Write_Reg(fd, 0xf6, 0x00 );
	acm8623_Write_Reg(fd, 0xf7, 0x00 );
	acm8623_Write_Reg(fd, 0xf8, 0x00 );
	acm8623_Write_Reg(fd, 0xf9, 0x00 );
	acm8623_Write_Reg(fd, 0xfa, 0x00 );
	acm8623_Write_Reg(fd, 0xfb, 0x00 );
	acm8623_Write_Reg(fd, 0xfc, 0x00 );
	acm8623_Write_Reg(fd, 0xfd, 0x00 );
	acm8623_Write_Reg(fd, 0xfe, 0x00 );
	acm8623_Write_Reg(fd, 0xff, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x01 );
	acm8623_Write_Reg(fd, 0x1f, 0xf0 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x25, 0x40 );
	//ClassD Control Registers
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x04, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x01 );
	acm8623_Write_Reg(fd, 0x01, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x11, 0xc3 );
	acm8623_Write_Reg(fd, 0x02, 0x00 );
	acm8623_Write_Reg(fd, 0x03, 0x05 );
	acm8623_Write_Reg(fd, 0x01, 0x84 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x04, 0x02 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x00, 0x00 );
	acm8623_Write_Reg(fd, 0x04, 0x03 );

	close (fd);
	return 0;
}

__initcall(reset_acm8623);

static int reg_set(int argc, char *argv[])
{
	int fd, res;
	uint8_t addr, val;

	(void)argc;
	(void)argv;
	if (argc < 3) {
		return 0;
	}

	fd = open(dai_dev.i2c_dev, O_RDWR);
	if (fd < 0) {
		printf("acm8623 i2c1 open error\n");
		return -1;
	}
	/*set i2c config timeout: us*/
	ioctl(fd,I2CIOC_TIMEOUT,100);

	addr = strtoul(argv[1], NULL, 16);
	val = strtoul(argv[2], NULL, 16);
	printf("acm8623 i2c1 fd %d, set reg 0x%x to 0x%x\n",fd, addr, val);
	res = acm8623_Write_Reg(fd, addr, val);
	printf("reg res %d\n", res);
	acm8623_i2c_config_is_right(fd, addr, val);

	close(fd);
	return 0;
}

CONSOLE_CMD(acm8623_reg, NULL, reg_set, CONSOLE_CMD_MODE_SELF,
	"acm8623_reg addr val")

#if 0

/* audio path: cvbs audio--> ADC --> i2si-->i2so 
 *	i2si : L01;
 *   start i2si
 */
int i2si_fd = -1, i2so_fd = -1;
static int cvbs_audio_open(int argc, char *argv[])
{
	struct snd_pcm_params i2si_params = {0};
	int channels = 2;

	int rate = 44100;
	int periods = 16;
	int bitdepth = 16;
	snd_pcm_format_t format = SND_PCM_FORMAT_S16_LE;
	int align = SND_PCM_ALIGN_RIGHT;
	snd_pcm_access_t access = SND_PCM_ACCESS_RW_INTERLEAVED;
	int period_size = 1536;

	int read_size = period_size;
	int ret = 0;
	snd_pcm_uframes_t poll_size = period_size;
	struct snd_pcm_params params = {0};

	if((i2si_fd >= 0) && (i2so_fd >= 0))
		return 0;

	i2si_fd = open("/dev/sndC0i2si", O_WRONLY);
	if(i2si_fd < 0){
		printf("Open /dev/sndC0i2si fail\n");
		return -1;
	}

	printf("ioctl````\n");
	struct adc_src_mode src_mode = {"linein"};
	ioctl(i2si_fd, SND_IOCTL_SET_acm8623_INPUT, &src_mode);

	i2si_params.access = access;
	i2si_params.format = format;
	i2si_params.sync_mode = 0;
	i2si_params.align = align;
	i2si_params.rate = rate;
	i2si_params.channels = channels;
	i2si_params.period_size = period_size;
	i2si_params.periods = periods;
	i2si_params.bitdepth = bitdepth;
	i2si_params.start_threshold = 1;
	i2si_params.pcm_source = SND_PCM_SOURCE_AUDPAD;
	i2si_params.pcm_dest = SND_PCM_DEST_BYPASS;
	ret = ioctl(i2si_fd, SND_IOCTL_HW_PARAMS, &i2si_params);
	if (ret < 0) {
		printf("SND_IOCTL_HW_PARAMS error \n");
		close(i2si_fd);
		i2si_fd = -1;
		return -1;
	}

	i2so_fd = open("/dev/sndC0i2so", O_WRONLY);
	if (i2so_fd < 0) {
		printf("Open /dev/sndC0i2so error \n");
		close(i2si_fd);
		i2si_fd = -1;
		return -1;
	}

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.sync_mode = 0;
	params.align = align;
	params.rate = rate;

	params.channels = channels;
	params.period_size = read_size;
	params.periods = periods;
	params.bitdepth = bitdepth;
	params.start_threshold = 2;
	ioctl(i2so_fd, SND_IOCTL_HW_PARAMS, &params);
	printf ("SND_IOCTL_HW_PARAMS done\n");

	ioctl(i2so_fd, SND_IOCTL_AVAIL_MIN, &poll_size);

	ioctl(i2si_fd, SND_IOCTL_START, 0);
	printf ("i2si_fd SND_IOCTL_START done\n");

	ioctl(i2so_fd, SND_IOCTL_START, 0);
	printf ("i2so_fd SND_IOCTL_START done\n");

	(void)argc;
	(void)argv;
	return 0;
}

static int cvbs_audio_close(int argc, char *argv[])
{
	printf(">>> cvbs_audio_close\n");
	if(i2so_fd >= 0)
	{
		printf ("cvbs_audio_close --i2so_fd, SND_IOCTL_HW_FREE \n");
		ioctl(i2so_fd, SND_IOCTL_DROP, 0);
		ioctl(i2so_fd, SND_IOCTL_HW_FREE, 0);
		close(i2so_fd);
		i2so_fd = -1;
	}
	if(i2si_fd >= 0){
		printf ("cvbs_audio_close --i2si_fd, SND_IOCTL_HW_FREE \n");
		ioctl(i2si_fd, SND_IOCTL_DROP, 0);
		ioctl(i2si_fd, SND_IOCTL_HW_FREE, 0);
		close(i2si_fd);
		i2si_fd = -1;
	}

	(void)argc;
	(void)argv;
	return 0;
}

static int mute_on(int argc, char *argv[])
{
	int fd = open("/dev/sndC0i2so", O_WRONLY);
	if (fd < 0)
		return 0;

	ioctl(fd, SND_IOCTL_SET_MUTE, 1);

	close(fd);
	return 0;
}

static int mute_off(int argc, char *argv[])
{
	int fd = open("/dev/sndC0i2so", O_WRONLY);
	if (fd < 0)
		return 0;

	ioctl(fd, SND_IOCTL_SET_MUTE, 0);

	close(fd);
	return 0;
}


CONSOLE_CMD(cvbs_on, NULL, cvbs_audio_open, CONSOLE_CMD_MODE_SELF,
	"cvbs_on")

CONSOLE_CMD(cvbs_off, NULL, cvbs_audio_close, CONSOLE_CMD_MODE_SELF,
	"cvbs_off")

CONSOLE_CMD(mute_on, NULL, mute_on, CONSOLE_CMD_MODE_SELF,
	"mute_on")
CONSOLE_CMD(mute_off, NULL, mute_off, CONSOLE_CMD_MODE_SELF,
	"mute_off")

#endif



