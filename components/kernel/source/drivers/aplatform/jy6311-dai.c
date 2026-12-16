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
#include <kernel/module.h>
#include "i2s_type.h"

struct dai_device {
	struct snd_capability cap;
	const char *i2c_dev;
	u32 i2c_slave_addr;
};

/* * Some devices do not support rates lower than 44100, remove those
 * low rates from the capability. */
#define SND_PCM_RATE_32K48K (SND_PCM_RATE_48000)

#define SND_PCM_RATE_44_1K (SND_PCM_RATE_44100)

static struct dai_device *dai_dev = NULL;
static struct dai_device *dai_dev_b = NULL;

static uint32_t jy6311_rates = (SND_PCM_RATE_32K48K | SND_PCM_RATE_44_1K);
static uint32_t jy6311_formats = (SND_PCM_FMTBIT_S16_LE | SND_PCM_FMTBIT_S24_LE 
									| SND_PCM_FMTBIT_S32_LE);

extern struct dai_device* create_common_dai_device(uint32_t rates, uint32_t formats);

#define SND_IN 1
#define SND_OUT 2
static int snd_direction = 0;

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

//uint8_t slave_addr = 0x44;

static int jy6311_Write_Reg(int fd, uint8_t slave_addr, uint8_t reg_addr, uint8_t pdata)
{
	return es_write_reg(fd, slave_addr, reg_addr, pdata);
}

static int jy6311_read_Reg(int fd, uint8_t slave_addr, uint8_t *pdata)
{
	return es_read_reg(fd, slave_addr, pdata);
}

static uint8_t read_data[2] = {0};

static int jy6311_i2c_config_is_right(int fd, uint8_t slave_addr, uint8_t chip_addr, uint8_t val)
{
	int ret;
	read_data[0] = chip_addr;
	ret = jy6311_read_Reg(fd, slave_addr, &read_data[0]);

	if (read_data[1] != val || ret < 0) {
		printf("jy6311_Write_Reg 0x%x error\n", chip_addr);
	} else {
		printf("chip_addr 0x%x: val %d is right\n", chip_addr, val);
	}
	return ret;
}

static int do_not_cfg = 0;
static int jy6311_dai_hw_params(struct snd_soc_dai *dai, struct snd_pcm_params *params)
{
	struct dai_device *dai_dev = dai->priv;
	int fd = open(dai_dev->i2c_dev, O_RDWR);
	if (fd < 0) {
		printf("jy6311 i2c open error\n");
		return -1;
	}

	/* set i2c config timeout: us */
	ioctl(fd,I2CIOC_TIMEOUT,100);
	printf("dai->name %s\n", dai->name);
	if ((!strcmp("jy6311-for-i2so-dai", dai->name)) 
		|| (!strcmp("jy6311b-for-i2so-dai", dai->name))) {
		printf("cfg snd out\n");
		snd_direction |= SND_OUT;
	} else if ((!strcmp("jy6311-for-i2si-dai", dai->name)) 
		|| (!strcmp("jy6311b-for-i2si-dai", dai->name))) {
		printf("cfg snd in\n");
		snd_direction |= SND_IN;
	}
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x18, 0xA0);  // pad disable for not use
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x81, 0x93);  // DAC ramp auto enable
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x7E, 0x66);  // analog_tune1
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x7F, 0x52);  // analog_tune2
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x85, 0x0C);  // analog_tune3
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x01, 0xad);  // ALDO power & reference enabled
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0A, 0x01);  // System clock source configuration enabled
	if (snd_direction & SND_OUT) {
		/* Clock div */
		if (params->rate == 48000) {
			jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0C, 0x25); // DAC_FS=48K
		}
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0E, 0x20); // DAC_CLK divider ratio
		/* ADDA enable */ 
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x3A, 0x03); // DAC digital enable
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x80, 0x2B); // DAC analog enable	
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x3b, 0xbf); // DAC analog enable
	}
	/* I2S config */
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0B, 0xff);//0xF0);// CLK gating disable
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x10, 0x07);//0x03);// I2S enable
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x11, 0x01); // BCLK DIV
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x12, 0x3F); // LRCK DIV
	jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x13, 0x04); // I2S format
	jy6311_i2c_config_is_right(fd, dai_dev->i2c_slave_addr, 0x13, 0x04);

	if (snd_direction & SND_IN) {
		if (params->rate == 48000) {
			jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0C, 0x55); // DAC_FS=48K
			jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0D, 0x11); // CLK gating disable
		} else if (params->rate == 16000) {
			jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0C, 0x25); // DAC_FS=48K
			jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0D, 0x22); // CLK gating disable
		}
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x02, 0x49);
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0A, 0x01); // DAC_FS=48K
		
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x7A, 0xA7); // DAC analog enable
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x1A, 0x07);  // ADC digital enable
	}

	return 0;
}

static int jy6311_dai_trigger(struct snd_soc_dai *dai, unsigned int cmd)
{
	return 0;
}

static int jy6311_dai_ioctl(struct snd_soc_dai *dai, unsigned int cmd, void *arg)
{
	return 0;
}

static int jy6311_dai_get_capability(struct snd_soc_dai *dai,
				   struct snd_capability *cap)
{
	struct dai_device *dev = dai->priv;

	memcpy(cap, &dev->cap, sizeof(*cap));

	return 0;
}

static int jy6311_dai_hw_free(struct snd_soc_dai *dai)
{
	int fd;
	struct dai_device *dai_dev = dai->priv;
	return 0;
	fd = open(dai_dev->i2c_dev, O_RDWR);
	if (fd < 0) {
		printf("jy6311 i2c1 open error\n");
		return -1;
	}
	ioctl(fd,I2CIOC_TIMEOUT,100);
	printf("enter jy6311_dai_free\n");
	printf("free dai->name %s\n", dai->name);
	/* only mute line in, do not mute line out */
	if ((!strcmp("jy6311-for-i2so-dai", dai->name)) 
		|| (!strcmp("jy6311b-for-i2so-dai", dai->name))) {
		snd_direction &= ~SND_OUT;
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x80, 0x28);// DAC analog disable
		jy6311_i2c_config_is_right(fd, dai_dev->i2c_slave_addr, 0x80, 0x28);
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x3A, 0x01);// DAC digital disable
		/* Clock gate */
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0B, 0x00);// CLK gating disable
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x10, 0x00);// I2S clk gating
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0A, 0x00);// System clock source disabled
		/* Power Off */
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x01, 0x8C);

	} else if ((!strcmp("jy6311-for-i2si-dai", dai->name)) 
		|| (!strcmp("jy6311b-for-i2si-dai", dai->name))) {
		snd_direction &= ~SND_IN;
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x1A, 0x06);
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x7A, 0xA0);
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0B, 0x00);  // CLK gating disable
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x10, 0x00);  // I2S clk gating
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x0A, 0x00);  // System clock source disabled
		/* Power Off */
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x02, 0x48);  // MICBIAS disabled
		jy6311_Write_Reg(fd, dai_dev->i2c_slave_addr, 0x01, 0x8C);  // ALDO power & reference disabled
	}
	close (fd);
	return 0;
}

static struct snd_soc_dai_driver jy6311_dai_driver = {
	.hw_params = jy6311_dai_hw_params,
	.trigger = jy6311_dai_trigger,
	.ioctl = jy6311_dai_ioctl,
	.get_capability = jy6311_dai_get_capability,
	.hw_free = jy6311_dai_hw_free,
};

static struct snd_soc_dai_driver jy6311b_dai_driver = {
	.hw_params = jy6311_dai_hw_params,
	.trigger = jy6311_dai_trigger,
	.ioctl = jy6311_dai_ioctl,
	.get_capability = jy6311_dai_get_capability,
	.hw_free = jy6311_dai_hw_free,
};

static int jy6311_node_is_enabled(const char *device_path, int *out_np)
{
	int np;
	const char *status;

	if (!device_path) {
		return 0;
	}

	np = fdt_node_probe_by_path(device_path);
	if (np < 0) {
		return 0;
	}

	if (!fdt_get_property_string_index(np, "status", 0, &status) &&
		!strcmp(status, "disabled")) {
		return 0;
	}

	if (out_np) {
		*out_np = np;
	}

	return 1;
}

struct jy6311_dai_config {
	const char *name;
	void *priv;
};
	
#define JY6311_DAI_COUNT 2

static struct jy6311_dai_config jy6311_dai_configs[JY6311_DAI_COUNT];

static struct jy6311_dai_config jy6311b_dai_configs[JY6311_DAI_COUNT];

static int jy6311_dai_config_init(int type)
{
	if (type == I2S_A) {
		jy6311_dai_configs[0].name = "jy6311-for-i2so-dai";
		jy6311_dai_configs[0].priv = dai_dev;
		jy6311_dai_configs[1].name = "jy6311-for-i2si-dai";
		jy6311_dai_configs[1].priv = dai_dev;

	} else if (type == I2S_B) {
		jy6311b_dai_configs[0].name = "jy6311b-for-i2so-dai";
		jy6311b_dai_configs[0].priv = dai_dev_b;
		jy6311b_dai_configs[1].name = "jy6311b-for-i2si-dai";
		jy6311b_dai_configs[1].priv = dai_dev_b;
	}
	return 0;
}

static int jy6311_common_init(int np, struct snd_soc_dai_driver *dai_driver,
		struct dai_device *dai_dev_ptr, const struct jy6311_dai_config *dais, size_t num_dais)
{
	if (np < 0 || !dai_driver || !dai_dev_ptr || !dais || !num_dais) {
		return 0;
	}

	// Get I2C configuration
	if (fdt_get_property_string_index(np, "i2c-devpath", 0, &(dai_dev_ptr->i2c_dev))) {
		return 0;
	}

	if(fdt_get_property_u_32_index(np, "slave-addr", 0, &(dai_dev_ptr->i2c_slave_addr))) {
		dai_dev_ptr->i2c_slave_addr = 0x44;
	}

	// Register all DAI
	for (size_t i = 0; i < num_dais; i++) {
		struct snd_soc_dai *dai = malloc(sizeof(struct snd_soc_dai));
		if (!dai) {
			printf("jy6311 soc dai malloc fail\n");
			return 0;
		}
		dai->name = dais[i].name;
		dai->driver = dai_driver;
		dai->priv = dais[i].priv;
		snd_soc_register_dai(dai);
	}

	return 0;
}

int jy6311_dai_init(void)
{
	int np = -1;

	if (!jy6311_node_is_enabled("/hcrtos/jy6311", &np)) {
		return 0;
	}

	dai_dev = create_common_dai_device(jy6311_rates, jy6311_formats);
	if (!dai_dev) {
		return 0;
	}
	jy6311_dai_config_init(I2S_A);
	return jy6311_common_init(np, &jy6311_dai_driver, dai_dev,
		jy6311_dai_configs, JY6311_DAI_COUNT);
}

int jy6311b_dai_init(void)
{
	int np = -1;

	if (!jy6311_node_is_enabled("/hcrtos/jy6311b", &np)) {
		return 0;
	}

	dai_dev_b = create_common_dai_device(jy6311_rates, jy6311_formats);
	if (!dai_dev_b) {
		return 0;
	}
	jy6311_dai_config_init(I2S_B);
	return jy6311_common_init(np, &jy6311b_dai_driver, dai_dev_b,
		jy6311b_dai_configs, JY6311_DAI_COUNT);
}

int reset_jy6311(int type)
{
	//open clock;
	struct snd_pcm_params params = {0};
	int fd = -1;
	printf("enter reset_jy6311\n");
	
	struct dai_device *dev = NULL;
	if (type == I2S_A) {
		dev = dai_dev;
	} else if (type == I2S_B) {
		dev = dai_dev_b;
	}

	if(!dev) {
		return 0;
	}
	
	if (!dev->i2c_dev) {
		printf("6311 no i2c\n");
		return 0;
	}
	if (type == I2S_A) {
		fd = open("/dev/sndC0i2so", O_WRONLY);
	} else if (type == I2S_B) {
		fd = open("/dev/sndC0i2sob", O_WRONLY);
	}
	if (fd < 0) {
		printf("6311 open i2so fail\n");
		return 0;
	}

	do_not_cfg = 1;
	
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

	//open jy6311's dac & adc
	fd = open(dev->i2c_dev, O_RDWR);
	if (fd < 0) {
		printf("jy6311 i2c open error\n");
		return -1;
	}
	printf("jy6311 open i2c ok\n");
	/* set i2c config timeout: us */
	ioctl(fd,I2CIOC_TIMEOUT,100);

	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x18, 0xA0);  // pad disable for not use
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x81, 0x93);  // DAC ramp auto enable
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x7E, 0x66);  // analog_tune1
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x7F, 0x52);  // analog_tune2
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x85, 0x0C);  // analog_tune3
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x01, 0xad);  // ALDO power & reference enabled
	/* Clock div */
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x0A, 0x01);  // System clock source configuration enabled
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x0C, 0x25);  // DAC_FS=48K
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x0E, 0x20);  // DAC_CLK divider ratio
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x0B, 0xF0);  // CLK gating disable
	/* I2S config */
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x10, 0x03); // I2S enable
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x11, 0x01); // BCLK DIV
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x12, 0x3F); // LRCK DIV
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x13, 0x04); // I2S format
	jy6311_i2c_config_is_right(fd, dev->i2c_slave_addr, 0x13, 0x04);
	/* ADDA enable */ 
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x3A, 0x03); // DAC digital enable
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x80, 0x2B); // DAC analog enable	
	jy6311_Write_Reg(fd, dev->i2c_slave_addr, 0x3b, 0xbf); // DAC analog enable
	close (fd);
	return 0;
}

int reset_jy6311_a(void)
{
	reset_jy6311(I2S_A);
	return 0;
}

int reset_jy6311_b(void)
{
	reset_jy6311(I2S_B);
	return 0;
}

static int reg_set(int argc, char *argv[])
{
	int fd, res;
	uint8_t addr, val;

	(void)argc;
	(void)argv;
	if (argc < 4) {
		return 0;
	}
	struct dai_device *dev = NULL;

	if (atoi(argv[1]) == I2S_A)
		dev = dai_dev;
	else if (atoi(argv[1]) == I2S_B)
		dev = dai_dev_b;

	if(!dev) {
		return 0;
	}

	fd = open(dev->i2c_dev, O_RDWR);
	if (fd < 0) {
		printf("jy6311 i2c open error\n");
		return -1;
	}
	/* set i2c config timeout: us */
	ioctl(fd,I2CIOC_TIMEOUT,100);

	addr = strtoul(argv[2], NULL, 16);
	val = strtoul(argv[3], NULL, 16);
	printf("jy6311 i2c fd %d, set reg 0x%x to 0x%x\n",fd, addr, val);
	res = jy6311_Write_Reg(fd, dev->i2c_slave_addr, addr, val);
	printf("reg res %d\n", res);
	jy6311_i2c_config_is_right(fd, dev->i2c_slave_addr, addr, val);

	close(fd);
	return 0;
}

CONSOLE_CMD(jy6311_reg, NULL, reg_set, CONSOLE_CMD_MODE_SELF,
	"jy6311_reg 0/1 addr val")
