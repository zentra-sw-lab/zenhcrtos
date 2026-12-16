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

static int es9018_Write_Reg(int fd, uint8_t reg_addr, uint8_t pdata)
{
	uint8_t slave_addr = 0x48;
	if(i2c_slave_addr != 0){
		slave_addr = (uint8_t)i2c_slave_addr;
	}
	return es_write_reg(fd, slave_addr, reg_addr, pdata);
}

static int es9018_read_Reg(int fd, uint8_t *pdata)
{
	uint8_t slave_addr = 0x48;
	if(i2c_slave_addr != 0){
		slave_addr = (uint8_t)i2c_slave_addr;
	}
	return es_read_reg(fd, slave_addr, pdata);
}

static uint8_t read_data[2] = {0};

static int es9018_i2c_config_is_right(int fd, uint8_t chip_addr, uint8_t val)
{
	int ret;

	read_data[0] = chip_addr;
	ret = es9018_read_Reg(fd, &read_data[0]);

	if (read_data[1] != val || ret < 0) {
		printf("es9018_Write_Reg 0x%x error\n", chip_addr);
	} else {
		printf("es9018_Write_Reg chip_addr 0x%x: val 0x%x is right\n", chip_addr, val);
	}

	return ret;
}

static int es9018_dai_hw_params(struct snd_soc_dai *dai, struct snd_pcm_params *params)
{
	return 0;
}

static int es9018_dai_trigger(struct snd_soc_dai *dai, unsigned int cmd)
{
	return 0;
}

static int es9018_dai_ioctl(struct snd_soc_dai *dai, unsigned int cmd, void *arg)
{
	return 0;
}

static int es9018_dai_get_capability(struct snd_soc_dai *dai,
				   struct snd_capability *cap)
{
	struct dai_device *dev = dai->priv;

	memcpy(cap, &dev->cap, sizeof(*cap));

	return 0;
}

static int es9018_dai_hw_free(struct snd_soc_dai *dai)
{
	return 0;
}

static struct snd_soc_dai_driver es9018_dai_driver = {
	.hw_params = es9018_dai_hw_params,
	.trigger = es9018_dai_trigger,
	.ioctl = es9018_dai_ioctl,
	.get_capability = es9018_dai_get_capability,
	.hw_free = es9018_dai_hw_free,
};

static struct snd_soc_dai es9018_for_i2so_dai = {
	.name = "es9018-for-i2so-dai",
	.driver = &es9018_dai_driver,
	.priv = &dai_dev,
};

int es9018_dai_init(void)
{
	int np;
	const char *status;
	dai_dev.i2c_dev = NULL;
	printf("nenter acm8623_dai_init\n");
	np = fdt_node_probe_by_path("/hcrtos/es9018");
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
	snd_soc_register_dai(&es9018_for_i2so_dai);

	return 0;
}

#include <kernel/module.h>
static int reset_es9018(void)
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

	//open es9018's dac
	fd = open(dai_dev.i2c_dev, O_RDWR);
	if (fd < 0) {
		printf("es9018 i2c open error\n");
		return -1;
	}
	printf("es9018 open %s ok\n", dai_dev.i2c_dev);

	/*set i2c config timeout: us*/
	ioctl(fd,I2CIOC_TIMEOUT,100);
	es9018_Write_Reg(fd, 0x01, 0x8c);//i2s mode,32bitdepth,es9018 is slave mode
	//es9018_Write_Reg(fd, 0x01, 0x0c);//i2s mode,16bitdepth,es9018 is slave mode
	es9018_i2c_config_is_right(fd, 0x01, 0x8c);
	es9018_Write_Reg(fd, 0x02, 0x03 );
	es9018_Write_Reg(fd, 0x03, 0x01 );
	es9018_Write_Reg(fd, 0x06, 0x00 );
	es9018_Write_Reg(fd, 0x04, 0x7f );
	es9018_Write_Reg(fd, 0x05, 0x7f );
	es9018_i2c_config_is_right(fd, 0x05, 0x7f);
#if 0//add to open es9018 master mode
	es9018_Write_Reg(fd, 0x08, 0x13 );
	es9018_i2c_config_is_right(fd, 0x08, 0x13);//use gpio1 output mclk

	es9018_Write_Reg(fd, 0x0a, 0xa0 );
	es9018_i2c_config_is_right(fd, 0x0a, 0xa0);//enable master mode,bclk=mclk/8;bclk=64*lrclk
#endif
	close (fd);
	return 0;
}

__initcall(reset_es9018);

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
		printf("es9018 i2c open error\n");
		return -1;
	}
	/*set i2c config timeout: us*/
	ioctl(fd,I2CIOC_TIMEOUT,100);

	addr = strtoul(argv[1], NULL, 16);
	val = strtoul(argv[2], NULL, 16);
	printf("es9018 i2c fd %d, set reg 0x%x to 0x%x\n",fd, addr, val);
	res = es9018_Write_Reg(fd, addr, val);
	printf("reg res %d\n", res);
	es9018_i2c_config_is_right(fd, addr, val);

	close(fd);
	return 0;
}

CONSOLE_CMD(es9018_reg, NULL, reg_set, CONSOLE_CMD_MODE_SELF, "es9018_reg addr val")
