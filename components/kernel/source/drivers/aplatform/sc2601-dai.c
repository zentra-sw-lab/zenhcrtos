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
static u32 sc2601_adc_gain = 0xBF;
static u32 sc2601_dac_gain = 0xBF;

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

static int sc2601_Write_Reg(int fd, uint8_t reg_addr, uint8_t pdata)
{
	uint8_t slave_addr = 0x18;
	if(i2c_slave_addr != 0){
		slave_addr = (uint8_t)i2c_slave_addr;
	}
	return es_write_reg(fd, slave_addr, reg_addr, pdata);
}

static int sc2601_read_Reg(int fd, uint8_t *pdata)
{
	uint8_t slave_addr = 0x18;
	if(i2c_slave_addr != 0){
		slave_addr = (uint8_t)i2c_slave_addr;
	}
	return es_read_reg(fd, slave_addr, pdata);
}

static uint8_t read_data[2] = {0};

static int sc2601_i2c_config_is_right(int fd, uint8_t chip_addr, uint8_t val)
{
	int ret;

	read_data[0] = chip_addr;
	ret = sc2601_read_Reg(fd, &read_data[0]);

	if (read_data[1] != val || ret < 0) {
		printf("sc2601_Write_Reg 0x%x error\n", chip_addr);
	} else {
		printf("sc2601_Write_Reg chip_addr 0x%x: val 0x%x is right\n", chip_addr, val);
	}

	return ret;
}

static int sc2601_dai_hw_params(struct snd_soc_dai *dai, struct snd_pcm_params *params)
{
	return 0;
}

static int sc2601_dai_trigger(struct snd_soc_dai *dai, unsigned int cmd)
{
	return 0;
}

static int sc2601_dai_ioctl(struct snd_soc_dai *dai, unsigned int cmd, void *arg)
{
	return 0;
}

static int sc2601_dai_get_capability(struct snd_soc_dai *dai,
				   struct snd_capability *cap)
{
	struct dai_device *dev = dai->priv;

	memcpy(cap, &dev->cap, sizeof(*cap));

	return 0;
}

static int sc2601_dai_hw_free(struct snd_soc_dai *dai)
{
	return 0;
}

static struct snd_soc_dai_driver sc2601_dai_driver = {
	.hw_params = sc2601_dai_hw_params,
	.trigger = sc2601_dai_trigger,
	.ioctl = sc2601_dai_ioctl,
	.get_capability = sc2601_dai_get_capability,
	.hw_free = sc2601_dai_hw_free,
};

static struct snd_soc_dai sc2601_for_i2so_dai = {
	.name = "sc2601-for-i2so-dai",
	.driver = &sc2601_dai_driver,
	.priv = &dai_dev,
};
static struct snd_soc_dai sc2601_for_i2si_dai = {
	.name = "sc2601-for-i2si-dai",
	.driver = &sc2601_dai_driver,
	.priv = &dai_dev,
};

static int sc2601_get_dts_node(void)
{
	int np;
	const char *status = NULL;

	np = fdt_node_probe_by_path("/hcrtos/sc2601");
	if (np < 0) {
		printf("has no sc2601\n");
		return np;
	}

	if (fdt_get_property_string_index(np, "status", 0, &status) != 0) {
		printf("2601 has no status\n");
		return -1;
	}

	if (strcmp(status, "okay") != 0) {
		printf("2601 status not ok\n");
		return -1;
	}

	return np;
}

int sc2601_dai_init(void)
{
	int np;
	dai_dev.i2c_dev = NULL;
	sc2601_adc_gain = 0xBF;
	sc2601_dac_gain = 0xBF;
	printf("enter sc2601_dai_init\n");
	np = sc2601_get_dts_node();
	if (np < 0) {
		return 0;
	}

	if (fdt_get_property_string_index(np, "i2c-devpath", 0, &(dai_dev.i2c_dev))) {
		return 0;
	}

	fdt_get_property_u_32_index(np, "adc-gain", 0, &sc2601_adc_gain);
	fdt_get_property_u_32_index(np, "dac-gain", 0, &sc2601_dac_gain);

	snd_soc_register_dai(&sc2601_for_i2so_dai);
	snd_soc_register_dai(&sc2601_for_i2si_dai);
	return 0;
}

#include <kernel/module.h>
int reset_sc2601(void)
{
	//open clock;
	struct snd_pcm_params params = {0};
	int fd;
	int np;

	np = sc2601_get_dts_node();
	if (np < 0) {
		return 0;
	}

	if (!dai_dev.i2c_dev &&
	    fdt_get_property_string_index(np, "i2c-devpath", 0, &(dai_dev.i2c_dev))) {
		return 0;
	}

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

	//open sc2601's codec
	fd = open(dai_dev.i2c_dev, O_RDWR);
	if (fd < 0) {
		printf("sc2601 i2c open error\n");
		return -1;
	}
	printf("sc2601 open %s ok\n", dai_dev.i2c_dev);

	/*set i2c config timeout: us*/
	ioctl(fd,I2CIOC_TIMEOUT,100);
	sc2601_Write_Reg(fd, 0x01, 0x3f); // clk on
	sc2601_i2c_config_is_right(fd, 0x01, 0x3f);
	sc2601_Write_Reg(fd, 0x00, 0x80); // reset release slave mode
	sc2601_Write_Reg(fd, 0x0D, 0x03); // power on (common)
	sc2601_Write_Reg(fd, 0x0E, 0x00); // power on (ADC)
	sc2601_Write_Reg(fd, 0x12, 0x00); // power on (DAC)
	sc2601_Write_Reg(fd, 0x09, 0x0C); // DAC 16 BIT I2S
	sc2601_Write_Reg(fd, 0x0A, 0x0C); // ADC 16 BIT I2S
	sc2601_Write_Reg(fd, 0x6E, 0xB4); // 16 BIT I2S
	sc2601_Write_Reg(fd, 0x4D, 0x1C);
	sc2601_Write_Reg(fd, 0x7A, 0x20);
	sc2601_Write_Reg(fd, 0x67, 0x01);
	sc2601_Write_Reg(fd, 0x17, 0x00);
	sc2601_Write_Reg(fd, 0x17, (uint8_t)sc2601_adc_gain);
	sc2601_i2c_config_is_right(fd, 0x17, (uint8_t)sc2601_adc_gain);
	sc2601_Write_Reg(fd, 0x32, 0x00);
	sc2601_Write_Reg(fd, 0x32, (uint8_t)sc2601_dac_gain);
	sc2601_i2c_config_is_right(fd, 0x32, (uint8_t)sc2601_dac_gain);
	close (fd);
	return 0;
}

__initcall(reset_sc2601);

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
		printf("sc2601 i2c open error\n");
		return -1;
	}
	/*set i2c config timeout: us*/
	ioctl(fd,I2CIOC_TIMEOUT,100);

	addr = strtoul(argv[1], NULL, 16);
	val = strtoul(argv[2], NULL, 16);
	printf("sc2601 i2c fd %d, set reg 0x%x to 0x%x\n",fd, addr, val);
	res = sc2601_Write_Reg(fd, addr, val);
	printf("reg res %d\n", res);
	sc2601_i2c_config_is_right(fd, addr, val);

	close(fd);
	return 0;
}

CONSOLE_CMD(sc2601_reg, NULL, reg_set, CONSOLE_CMD_MODE_SELF, "sc2601_reg addr val")
