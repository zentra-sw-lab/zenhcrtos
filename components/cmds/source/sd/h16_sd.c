#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <kernel/delay.h>
#include <linux/delay.h>
#include <kernel/lib/console.h>
#include <asm-generic/div64.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <kernel/lib/console.h>

#include <hcuapi/iocbase.h>
#include "dw_mmc.h"
#include "my_code.h"

struct dwmci_host g_mmc_host[MMC_INSTANCE_NUM];
struct mmc_config g_mmc_cfg[MMC_INSTANCE_NUM];

static unsigned char *g_sd_src = NULL;
u32 test_speed;//M
u8 test_bus_width;
/*
 * TRAN_SPEED bits 0:2 encode the frequency unit:
 * 0 = 100KHz, 1 = 1MHz, 2 = 10MHz, 3 = 100MHz, values 4 - 7 are reserved.
 * The values in fbase[] are divided by 10 to avoid floats in multiplier[].
 */
static const int fbase[] = {
	10000,
	100000,
	1000000,
	10000000,
	0,	/* reserved */
	0,	/* reserved */
	0,	/* reserved */
	0,	/* reserved */
};

/* Multiplier values for TRAN_SPEED.  Multiplied by 10 to be nice
 * to platforms without floating point.
 */
static const u8 multipliers[] = {
	0,	/* reserved */
	10,
	12,
	13,
	15,
	20,
	25,
	30,
	35,
	40,
	45,
	50,
	55,
	60,
	70,
	80,
};
static int sd_entry(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return 0;
}

static u64 mmc_lldiv(u64 dividend, u32 divisor)
{
	u64 __res = dividend;
	do_div(__res, divisor);
	return(__res);
}

static int issue_cmd0(struct dwmci_host *host,unsigned int arg, unsigned resp_type)
{
	struct mmc_cmd cmd;
	int err;

	udelay(1000);

	cmd.cmdidx = MMC_CMD_GO_IDLE_STATE;
	cmd.cmdarg = arg;
	cmd.resp_type = resp_type;

	err = dwmci_send_cmd(host, &cmd, NULL);

	if (err)
		return err;

	udelay(2000);
	return 0;
}

static int mmc_go_preidle(struct dwmci_host *host)
{
	issue_cmd0(host,MMC_GO_PRE_IDLE_STATE_ARG,MMC_RSP_NONE | MMC_CMD_BC);
}

static int mmc_send_ext_csd(struct dwmci_host *host, u8 *ext_csd)
{
	struct mmc_cmd cmd;
	struct mmc_data data;
	int err;

	/* Get the Card Status Register */
	cmd.cmdidx = MMC_CMD_SEND_EXT_CSD;
	cmd.resp_type = MMC_RSP_R1;
	cmd.cmdarg = 0;

	data.dest = (char *)ext_csd;
	data.blocks = 1;
	data.blocksize = MMC_MAX_BLOCK_LEN;
	data.flags = MMC_DATA_READ;

	err = dwmci_send_cmd(host, &cmd, &data);

	return err;
}

static int mmc_go_idle(struct dwmci_host *host)
{
	issue_cmd0(host,MMC_GO_IDLE_STATE_ARG,MMC_RSP_NONE);
}

static int mmc_do_boot(struct dwmci_host *host,u8 * dst,unsigned int boot_blocks)
{
	struct mmc_cmd cmd;
	struct mmc_data data;
	int err;

	udelay(1000);

	cmd.cmdidx = MMC_CMD_GO_IDLE_STATE;
	cmd.cmdarg = MMC_BOOT_INITIATION_ARG;
	cmd.resp_type = MMC_RSP_NONE | MMC_CMD_ADTC;
	
	data.dest = (char *)dst;
	data.blocks = boot_blocks;
	data.blocksize = MMC_MAX_BLOCK_LEN;
	data.flags = MMC_DATA_READ;
	err = dwmci_send_cmd(host, &cmd, &data);

	if (err) {
		printf("[%s][%d] err\n",__FUNCTION__,__LINE__);
		return err;
	}

	udelay(2000);
	
	return 0;
}

void dump_mem(unsigned char *mem_data,unsigned int len)
{
	int i = 0;
	if (!mem_data) {
		return;
	}
	for (i = 0; i < len; i++) {
		printf("0x%02x ",mem_data[i]);
		if ((i+1) % 16 == 0) {
			printf("\n");
		}
	}
}

//not work
static int mmc_alt_boot_op(struct dwmci_host *host)
{
	unsigned int boot_blocks = 8192, ext_csd_boot_size = 8192 * 512;
	int ret = 0;
	u8 * dst = NULL;
	
	mmc_go_idle(host);
	msleep(10);
	issue_cmd0(host,MMC_GO_PRE_IDLE_STATE_ARG,MMC_RSP_NONE | MMC_CMD_AC);

	dst = malloc(ext_csd_boot_size);
	if (!dst) {
		printf("[%s][%d] malloc fail\n",__FUNCTION__,__LINE__);
	}
	memset(dst, 0, ext_csd_boot_size);
	mmc_do_boot(host,dst,1);
	dump_mem(dst,256);
	#if 0
	if (!memcmp(g_sd_src,dst,4*g_mmc_host.read_bl_len)) {
			printf("[%s][%d] memcmp ok \n",__FUNCTION__,__LINE__);
	}
	#endif
	free(dst);
err:
	return ret;
}

static int mmc_send_cmd_retry(struct dwmci_host *mmc, struct mmc_cmd *cmd,
			      struct mmc_data *data, uint retries)
{
	int ret;

	do {
		ret = dwmci_send_cmd(mmc, cmd, data);
	} while (ret && retries--);

	return ret;
}

static int mmc_send_op_cond_iter(struct dwmci_host *host, int use_arg)
{
	struct mmc_cmd cmd;
	int err;

	cmd.cmdidx = MMC_CMD_SEND_OP_COND;
	cmd.resp_type = MMC_RSP_R3;
	cmd.cmdarg = 0;
	if (use_arg /*&& !mmc_host_is_spi(mmc)*/)
		cmd.cmdarg = OCR_HCS |
			(host->cfg->voltages &
			(host->ocr & OCR_VOLTAGE_MASK)) |
			(host->ocr & OCR_ACCESS_MODE);

	err = dwmci_send_cmd(host, &cmd, NULL);
	if (err)
		return err;
	host->ocr = cmd.response[0];
	return 0;
}

static int mmc_send_op_cond(struct dwmci_host *host)
{
	int err, i;
	int timeout = 10000;
	ulong start;
	unsigned int timeout_cnt = timeout/100;

	/* Some cards seem to need this */
	mmc_go_idle(host);
	/* Asking to the card its capabilities */
	for (i = 0; ; i++) {
		err = mmc_send_op_cond_iter(host, i != 0);
		if (err) {
			printf("[%s][%d],err=%d\n",__FUNCTION__,__LINE__,err);
			return err;
		}

		/* exit if not busy (flag seems to be inverted) */
		if (host->ocr & OCR_BUSY)
			break;
		timeout_cnt--;
		if (timeout_cnt == 0) {
			printf("[%s][%d] timeout\n",__FUNCTION__,__LINE__);
			return -ETIMEDOUT;
		}
		udelay(100);
	}
	host->op_cond_pending = 1;
	printf("[%s][%d]ocr=0x%x timeout_cur_cnt=%d\n",__FUNCTION__,__LINE__,host->ocr,i);
	return 0;
}

static int mmc_complete_op_cond(struct dwmci_host *host)
{
	struct mmc_cmd cmd;
	int timeout = 10000;
	ulong start;
	int err;
	unsigned int timeout_cnt = timeout/100;

	host->op_cond_pending = 0;
	if (!(host->ocr & OCR_BUSY)) {
		/* Some cards seem to need this */
		mmc_go_idle(host);

		while (1) {
			err = mmc_send_op_cond_iter(host, 1);
			if (err)
				return err;
			if (host->ocr & OCR_BUSY)
				break;
			timeout_cnt--;
			if (timeout_cnt == 0)
				return -EOPNOTSUPP;
			udelay(100);
		}
	}

	host->version = MMC_VERSION_UNKNOWN;

	host->high_capacity = ((host->ocr & OCR_HCS) == OCR_HCS);
	host->rca = 1;

	return 0;
}

#if 0				  
void mmc_trace_state(struct dwmci_host *mmc, struct mmc_cmd *cmd)
{
	int status;

	status = (cmd->response[0] & MMC_STATUS_CURR_STATE) >> 9;
	printf("CURR STATE:%d\n", status);
}
#endif
static int mmc_send_status(struct dwmci_host *mmc, unsigned int *status)
{
  struct mmc_cmd cmd;
  int ret;

  cmd.cmdidx = MMC_CMD_SEND_STATUS;
  cmd.resp_type = MMC_RSP_R1;
  cmd.cmdarg = mmc->rca << 16;

  ret = mmc_send_cmd_retry(mmc, &cmd, NULL, 4);
  //mmc_trace_state(mmc, &cmd);
  if (!ret)
	  *status = cmd.response[0];

  return ret;
}

static int __mmc_switch(struct dwmci_host *mmc, u8 set, u8 index, u8 value,
			bool send_status)
{
	ulong start;
	unsigned int status;
	struct mmc_cmd cmd;
	int timeout_ms = DEFAULT_CMD6_TIMEOUT_MS;
	bool is_part_switch = (set == EXT_CSD_CMD_SET_NORMAL) &&
			      (index == EXT_CSD_PART_CONF);
	int ret;
	unsigned int timeout_cnt = timeout_ms/100;

	if (mmc->gen_cmd6_time)
		timeout_ms = mmc->gen_cmd6_time * 10;

	if (is_part_switch  && mmc->part_switch_time)
		timeout_ms = mmc->part_switch_time * 10;
	
	timeout_cnt = timeout_ms/100;
	cmd.cmdidx = MMC_CMD_SWITCH;
	cmd.resp_type = MMC_RSP_R1b;
	cmd.cmdarg = (MMC_SWITCH_MODE_WRITE_BYTE << 24) |
				 (index << 16) |
				 (value << 8);

	ret = mmc_send_cmd_retry(mmc, &cmd, NULL, 3);
	if (ret)
		return ret;
	
	/*
	 * In cases when neiter allowed to poll by using CMD13 nor we are
	 * capable of polling by using mmc_wait_dat0, then rely on waiting the
	 * stated timeout to be sufficient.
	 */
	if (ret == -ENOSYS && !send_status) {
		mdelay(timeout_ms);
		return 0;
	}

	if (!send_status)
		return 0;

	/* Finally wait until the card is ready or indicates a failure
	 * to switch. It doesn't hurt to use CMD13 here even if send_status
	 * is false, because by now (after 'timeout_ms' ms) the bus should be
	 * reliable.
	 */
	do {
		ret = mmc_send_status(mmc, &status);

		if (!ret && (status & MMC_STATUS_SWITCH_ERROR)) {
			printf("switch failed %d/%d/0x%x !\n", set, index,
				 value);
			return -EIO;
		}
		if (!ret && (status & MMC_STATUS_RDY_FOR_DATA) &&
		    (status & MMC_STATUS_CURR_STATE) == MMC_STATE_TRANS)
			return 0;
		udelay(100);
		timeout_cnt--;
		if (timeout_cnt == 0)
			break;
	} while (1);

	return -ETIMEDOUT;
}
			
static int mmc_switch(struct dwmci_host *mmc, u8 set, u8 index, u8 value)
{
	return __mmc_switch(mmc, set, index, value, true);
}

int mmc_boot_wp(struct dwmci_host *mmc)
{
	return mmc_switch(mmc, EXT_CSD_CMD_SET_NORMAL, EXT_CSD_BOOT_WP, 1);
}

static int mmc_set_signal_voltage(struct dwmci_host *mmc, uint signal_voltage)
{
	int err;

	if (mmc->signal_voltage == signal_voltage)
		return 0;

	mmc->signal_voltage = signal_voltage;

	if (signal_voltage == MMC_SIGNAL_VOLTAGE_330 )
	{
		hc_sys_mmc_ldo_mode_sel(mmc, H16XX_MMC_LDO_BYPASS_MODE);
	} else {
		hc_sys_mmc_ldo_mode_sel(mmc, H16XX_MMC_LDO_EN_MODE);
		hc_sys_mmc_ldo_vol_sel(mmc, H16XX_MMC_LDO_VOL_1V8);
	}
	
	// err = dwmci_set_ios(mmc);
	// if (err)
	// 	printf("unable to set voltage (err %d)\n", err);
	// return err;
}

static uint mmc_mode2freq(struct dwmci_host *mmc, enum bus_mode mode)
{
	static const int freqs[] = {
	      [MMC_LEGACY]	= 25000000,
	      [MMC_HS]		= 26000000,
	      [SD_HS]		= 50000000,
	      [MMC_HS_52]	= 52000000,
	      [MMC_DDR_52]	= 52000000,
	      [UHS_SDR12]	= 25000000,
	      [UHS_SDR25]	= 50000000,
	      [UHS_SDR50]	= 100000000,
	      [UHS_DDR50]	= 50000000,
	      [UHS_SDR104]	= 208000000,
	      [MMC_HS_200]	= 200000000,
	      [MMC_HS_400]	= 200000000,
	      [MMC_HS_400_ES]	= 200000000,
	};

	if (mode == MMC_LEGACY)
		return mmc->legacy_speed;
	else if (mode >= MMC_MODES_END)
		return 0;
	else
		return freqs[mode];
}

static bool mmc_is_mode_ddr(enum bus_mode mode)
{
	if (mode == MMC_DDR_52)
		return true;
	else
		return false;
}

static int mmc_select_mode(struct dwmci_host *mmc, enum bus_mode mode)
{
	mmc->selected_mode = mode;
	mmc->tran_speed = mmc_mode2freq(mmc, mode);
	mmc->ddr_mode = mmc_is_mode_ddr(mode);
	printf("selecting mode %d (freq : %d MHz)\n", mode,
		 mmc->tran_speed / 1000000);
	return 0;
}

static int mmc_set_bus_width(struct dwmci_host *mmc, uint width)
{
	mmc->bus_width = width;

	// return dwmci_set_ios(mmc);
	dwmci_set_buswidth(mmc, width);
}

static void mmc_set_initial_state(struct dwmci_host *mmc)
{
	int err;

	/* First try to set 3.3V. If it fails set to 1.8V */
	err = mmc_set_signal_voltage(mmc, MMC_SIGNAL_VOLTAGE_330);
	if (err != 0)
		err = mmc_set_signal_voltage(mmc, MMC_SIGNAL_VOLTAGE_180);
	if (err != 0)
		printf("mmc: failed to set signal voltage\n");

	mmc_select_mode(mmc, MMC_LEGACY);
	mmc_set_bus_width(mmc, 1);
	mmc_set_clock(mmc, mmc->clock, MMC_CLK_ENABLE);
}

static int mmc_send_if_cond(struct dwmci_host *mmc)
{
	struct mmc_cmd cmd;
	int err;

	cmd.cmdidx = SD_CMD_SEND_IF_COND;
	/* We set the bit if the host supports voltages between 2.7 and 3.6 V */
	cmd.cmdarg = ((mmc->cfg->voltages & 0xff8000) != 0) << 8 | 0xaa;
	cmd.resp_type = MMC_RSP_R7;

	err = dwmci_send_cmd(mmc, &cmd, NULL);

	if (err) {
		printf("[%s][%d] err = %d\n",__FUNCTION__,__LINE__,err);
		return err;
	}

	if ((cmd.response[0] & 0xff) != 0xaa) {
		printf("[%s][%d] EOPNOTSUPP\n",__FUNCTION__,__LINE__);
		return -EOPNOTSUPP;
	}
	else
		mmc->version = SD_VERSION_2;

	return 0;
}

static int sd_send_op_cond(struct dwmci_host *mmc, bool uhs_en)
{
	int timeout = 10000;
	int err;
	struct mmc_cmd cmd;

	while (1) {
		cmd.cmdidx = MMC_CMD_APP_CMD;
		cmd.resp_type = MMC_RSP_R1;
		cmd.cmdarg = 0;

		err = dwmci_send_cmd(mmc, &cmd, NULL);

		if (err)
			return err;

		cmd.cmdidx = SD_CMD_APP_SEND_OP_COND;
		cmd.resp_type = MMC_RSP_R3;

		/*
		 * Most cards do not answer if some reserved bits
		 * in the ocr are set. However, Some controller
		 * can set bit 7 (reserved for low voltages), but
		 * how to manage low voltages SD card is not yet
		 * specified.
		 */
		cmd.cmdarg = (mmc->cfg->voltages & 0xff8000);

		if (mmc->version == SD_VERSION_2)
			cmd.cmdarg |= OCR_HCS;

		if (uhs_en)
			cmd.cmdarg |= OCR_S18R;

		err = dwmci_send_cmd(mmc, &cmd, NULL);

		if (err)
			return err;

		if (cmd.response[0] & OCR_BUSY)
			break;

		if (timeout-- <= 0)
			return -EOPNOTSUPP;

		udelay(1000);
	}

	if (mmc->version != SD_VERSION_2)
		mmc->version = SD_VERSION_1_0;

	mmc->ocr = cmd.response[0];

	mmc->high_capacity = ((mmc->ocr & OCR_HCS) == OCR_HCS);
	mmc->rca = 0;

	return 0;
}

int mmc_get_op_cond(struct dwmci_host *mmc, bool quiet)
{
	int err = 0;
	bool uhs_en = false;
	if (mmc->has_init)
		return 0;
retry:
	mmc_set_initial_state(mmc);

	/* Reset the Card */
	err = mmc_go_idle(mmc);
	//return 0;
	if (err)
		return err;
	
	mmc_send_op_cond(mmc);

	mmc->hwpart = 0;
	
	/* Test for SD version 2 */
	err = mmc_send_if_cond(mmc);

	/* Now try to get the SD card's operating condition */
	err = sd_send_op_cond(mmc, uhs_en);
	/* If the command timed out, we check for an MMC card */
	if (err == -ETIMEDOUT) {
		err = mmc_send_op_cond(mmc);

		if (err) {
			if (!quiet)
				printf("Card did not respond to voltage select! : %d\n",
					err);
			return -EOPNOTSUPP;
		}
	}

	return err;
}

static int mmc_start_init(struct dwmci_host *mmc)
{
	bool no_card;
	int err = 0;

	/*
	 * all hosts are capable of 1 bit bus-width and able to use the legacy
	 * timings.
	 */
	mmc->host_caps = mmc->cfg->host_caps | MMC_CAP(MMC_LEGACY) |
			 MMC_MODE_1BIT;

	err = mmc_get_op_cond(mmc, false);

	if (!err)
		mmc->init_in_progress = 1;

	return err;
}

static int mmc_send_cmd_quirks(struct dwmci_host *mmc, struct mmc_cmd *cmd,
			       struct mmc_data *data, u32 quirk, uint retries)
{
	return dwmci_send_cmd(mmc, cmd, data);
}

int mmc_send_stop_transmission(struct dwmci_host *mmc, bool write)
{
   struct mmc_cmd cmd;

   cmd.cmdidx = MMC_CMD_STOP_TRANSMISSION;
   cmd.cmdarg = 0;
   /*
	* JEDEC Standard No. 84-B51 Page 126
	* CMD12 STOP_TRANSMISSION R1/R1b[3]
	* NOTE 3 R1 for read cases and R1b for write cases.
	*
	* Physical Layer Simplified Specification Version 9.00
	* 7.3.1.3 Detailed Command Description
	* CMD12 R1b
	*/
   cmd.resp_type = (IS_SD(mmc) || write) ? MMC_RSP_R1b : MMC_RSP_R1;

   return dwmci_send_cmd(mmc, &cmd, NULL);
}

int mmc_poll_for_busy(struct dwmci_host *mmc, int timeout_ms)
{
	unsigned int status;
	int err;

	while (1) {
		err = mmc_send_status(mmc, &status);
		if (err)
			return err;

		if ((status & MMC_STATUS_RDY_FOR_DATA) &&
		    (status & MMC_STATUS_CURR_STATE) !=
		     MMC_STATE_PRG)
			break;

		if (status & MMC_STATUS_MASK) {
			printf("[%s][%d] err\n",__FUNCTION__,__LINE__);
			return -ECOMM;
		}

		if (timeout_ms-- <= 0)
			break;

		udelay(1000);
	}

	if (timeout_ms <= 0) {
		printf("[%s][%d] err\n",__FUNCTION__,__LINE__);
		return -ETIMEDOUT;
	}

	return 0;
}

int mmc_set_blocklen(struct dwmci_host *mmc, int len)
{
	struct mmc_cmd cmd;

	if (mmc->ddr_mode)
		return 0;

	cmd.cmdidx = MMC_CMD_SET_BLOCKLEN;
	cmd.resp_type = MMC_RSP_R1;
	cmd.cmdarg = len;

	return mmc_send_cmd_quirks(mmc, &cmd, NULL,
				   MMC_QUIRK_RETRY_SET_BLOCKLEN, 4);
}

static int mmc_read_blocks(struct dwmci_host *mmc, void *dst, uint start,
			  uint blkcnt)
{
   struct mmc_cmd cmd;
   struct mmc_data data;
   int timeout_ms = 1000;

   if (blkcnt > 1)
	   cmd.cmdidx = MMC_CMD_READ_MULTIPLE_BLOCK;
   else
	   cmd.cmdidx = MMC_CMD_READ_SINGLE_BLOCK;

   if (mmc->high_capacity)
	   cmd.cmdarg = start;
   else
	   cmd.cmdarg = start * mmc->read_bl_len;

   cmd.resp_type = MMC_RSP_R1;

   data.dest = dst;
   data.blocks = blkcnt;
   data.blocksize = mmc->read_bl_len;
   data.flags = MMC_DATA_READ;

   if (dwmci_send_cmd(mmc, &cmd, &data)){
#ifdef SDMMC_DEBUG_Halt
	   sd_mmc_w_r_err_excpt();
#else
		return 0;
#endif
   }

   if (blkcnt > 1) {
	   if (mmc_send_stop_transmission(mmc, false)) {
		   printf("mmc fail to send stop cmd\n");
		   return 0;
	   }
   }

   /* Waiting for the ready status */
	if (mmc_poll_for_busy(mmc, timeout_ms))
		return 0;
   return blkcnt;
}

static ulong mmc_write_blocks(struct dwmci_host *mmc, u32 start,
	  u32 blkcnt, const void *src)
{
	struct mmc_cmd cmd;
	struct mmc_data data;
	int timeout_ms = 1000;

	if ((start + blkcnt) > mmc->lba) {
		printf("MMC: block number 0x%x exceeds max(0x %x)\n",
				start + blkcnt, mmc->lba);
		return 0;
	}

	if (blkcnt == 0)
		return 0;
	else if (blkcnt == 1)
		cmd.cmdidx = MMC_CMD_WRITE_SINGLE_BLOCK;
	else
		cmd.cmdidx = MMC_CMD_WRITE_MULTIPLE_BLOCK;

	if (mmc->high_capacity)
		cmd.cmdarg = start;
	else
		cmd.cmdarg = start * mmc->write_bl_len;

	cmd.resp_type = MMC_RSP_R1;

	data.src = src;
	data.blocks = blkcnt;
	data.blocksize = mmc->write_bl_len;
	data.flags = MMC_DATA_WRITE;

	if (dwmci_send_cmd(mmc, &cmd, &data)) {
		printf("mmc write failed\n");

#ifdef SDMMC_DEBUG_Halt
	   	sd_mmc_w_r_err_excpt();
#else
		return 0;
#endif
	}

	/* SPI multiblock writes terminate using a special
	* token, not a STOP_TRANSMISSION request.
	*/
	if (blkcnt > 1) {
		udelay(1000);
		cmd.cmdidx = MMC_CMD_STOP_TRANSMISSION;
		cmd.cmdarg = 0;
		cmd.resp_type = MMC_RSP_R1b;
		if (dwmci_send_cmd(mmc, &cmd, NULL)) {
			printf("mmc fail to send stop cmd\n");

#ifdef SDMMC_DEBUG_Halt
	   		sd_mmc_w_r_err_excpt();
#else
			return 0;
#endif
		}
	}

	/* Waiting for the ready status */
	if (mmc_poll_for_busy(mmc, timeout_ms))
		return 0;

	return blkcnt;
}

static int mmc_set_capacity(struct dwmci_host *mmc, int part_num)
{
	switch (part_num) {
	case 0:
		mmc->capacity = mmc->capacity_user;
		break;
	case 1:
	case 2:
		mmc->capacity = mmc->capacity_boot;
		break;
	case 3:
		mmc->capacity = mmc->capacity_rpmb;
		break;
	case 4:
	case 5:
	case 6:
	case 7:
		mmc->capacity = mmc->capacity_gp[part_num - 4];
		break;
	default:
		return -1;
	}
	mmc->lba = mmc_lldiv(mmc->capacity, mmc->read_bl_len);
	printf("[%s][%d] part_num = %d capacity=%lld,lba=%d\n",__FUNCTION__,__LINE__,part_num,\
		mmc->capacity,mmc->lba);
	return 0;
}	  
	  
int mmc_switch_part(struct dwmci_host *mmc, unsigned int part_num)
{
	int ret;
	int retry = 3;

	do {
		ret = mmc_switch(mmc, EXT_CSD_CMD_SET_NORMAL,
				 EXT_CSD_PART_CONF,
				 (mmc->part_config & ~PART_ACCESS_MASK)
				 | (part_num & PART_ACCESS_MASK));
	} while (ret && retry--);

	/*
	 * Set the capacity if the switch succeeded or was intended
	 * to return to representing the raw device.
	 */
	if ((ret == 0) || ((ret == -ENODEV) && (part_num == 0))) {
		ret = mmc_set_capacity(mmc, part_num);
	}

	return ret;
}	  

ulong mmc_bread(struct dwmci_host *mmc,unsigned char hwpart, u32 start, u32 blkcnt,
	  void *dst)
{
	int err;
	u32 cur, blocks_todo = blkcnt;
	uint b_max;

	if (blkcnt == 0)
		return 0;

	err = mmc_switch_part(mmc, hwpart);

	if (err < 0)
		return 0;

	if ((start + blkcnt) > mmc->lba) {
		printf("MMC: block number 0x%x exceeds max(0x%x)\n",
			start + blkcnt, mmc->lba);
		return 0;
	}

	if (mmc_set_blocklen(mmc, mmc->read_bl_len)) {
		printf("%s: Failed to set blocklen\n", __func__);
		return 0;
	}

	b_max = CONFIG_SYS_MMC_MAX_BLK_COUNT;//mmc_get_b_max(mmc, dst, blkcnt);

	do {
		cur = (blocks_todo > b_max) ? b_max : blocks_todo;
		if (mmc_read_blocks(mmc, dst, start, cur) != cur) {
			printf("%s: Failed to read blocks\n", __func__);
			return 0;
		}
		blocks_todo -= cur;
		start += cur;
		dst += cur * mmc->read_bl_len;
	} while (blocks_todo > 0);

	return blkcnt;
}

ulong mmc_bwrite(struct dwmci_host *mmc, unsigned char	hwpart, u32 start, u32 blkcnt,
	   const void *src)
{
	u32 cur, blocks_todo = blkcnt;
	int err;

	err = mmc_switch_part(mmc, hwpart);
	if (err < 0)
		return 0;
	printf("[%s][%d] write_bl_len =%d\n",__FUNCTION__,__LINE__,mmc->write_bl_len);
	if (mmc_set_blocklen(mmc, mmc->write_bl_len))
		return 0;
	printf("[%s][%d] blocks_todo = %d\n",__FUNCTION__,__LINE__,blocks_todo);
	do {
		cur = (blocks_todo > CONFIG_SYS_MMC_MAX_BLK_COUNT) ?
			CONFIG_SYS_MMC_MAX_BLK_COUNT : blocks_todo;
		if (mmc_write_blocks(mmc, start, cur, src) != cur)
			return 0;
		blocks_todo -= cur;
		start += cur;
		src += cur * mmc->write_bl_len;
	} while (blocks_todo > 0);
	printf("[%s][%d]\n",__FUNCTION__,__LINE__);
	return blkcnt;
}


static int sd_switch(struct dwmci_host *mmc, int mode, int group, u8 value, u8 *resp)
{
	struct mmc_cmd cmd;
	struct mmc_data data;

	/* Switch the frequency */
	cmd.cmdidx = SD_CMD_SWITCH_FUNC;
	cmd.resp_type = MMC_RSP_R1;
	cmd.cmdarg = (mode << 31) | 0xffffff;
	cmd.cmdarg &= ~(0xf << (group * 4));
	cmd.cmdarg |= value << (group * 4);

	data.dest = (char *)resp;
	data.blocksize = 64;
	data.blocks = 1;
	data.flags = MMC_DATA_READ;

	return dwmci_send_cmd(mmc, &cmd, &data);
}

static int mmc_startup_v4(struct dwmci_host *mmc)
{
	int err, i;
	u64 capacity;
	bool has_parts = false;
	bool part_completed;
	static const u32 mmc_versions[] = {
		MMC_VERSION_4,
		MMC_VERSION_4_1,
		MMC_VERSION_4_2,
		MMC_VERSION_4_3,
		MMC_VERSION_4_4,
		MMC_VERSION_4_41,
		MMC_VERSION_4_5,
		MMC_VERSION_5_0,
		MMC_VERSION_5_1
	};
	ALLOC_CACHE_ALIGN_BUFFER(u8, ext_csd, MMC_MAX_BLOCK_LEN);

	if (IS_SD(mmc) || (mmc->version < MMC_VERSION_4))
		return 0;

	/* check  ext_csd version and capacity */
	err = mmc_send_ext_csd(mmc, ext_csd);
	if (err)
		goto error;

	/* store the ext csd for future reference */
	if (!mmc->ext_csd)
		mmc->ext_csd = malloc(MMC_MAX_BLOCK_LEN);
	if (!mmc->ext_csd)
		return -ENOMEM;
	
	memcpy(mmc->ext_csd, ext_csd, MMC_MAX_BLOCK_LEN);
	if (ext_csd[EXT_CSD_REV] >= ARRAY_SIZE(mmc_versions))
		return -EINVAL;

	mmc->version = mmc_versions[ext_csd[EXT_CSD_REV]];
	printf("%s version %d.%d\n", IS_SD(mmc) ? "SD" : "MMC",
			EXTRACT_SDMMC_MAJOR_VERSION(mmc->version),
			EXTRACT_SDMMC_MINOR_VERSION(mmc->version));
	if (mmc->version >= MMC_VERSION_4_2) {
		/*
		 * According to the JEDEC Standard, the value of
		 * ext_csd's capacity is valid if the value is more
		 * than 2GB
		 */
		capacity = ext_csd[EXT_CSD_SEC_CNT] << 0
				| ext_csd[EXT_CSD_SEC_CNT + 1] << 8
				| ext_csd[EXT_CSD_SEC_CNT + 2] << 16
				| ext_csd[EXT_CSD_SEC_CNT + 3] << 24;
		capacity *= MMC_MAX_BLOCK_LEN;
		if ((capacity >> 20) > 2 * 1024)
			mmc->capacity_user = capacity;
	}
	printf("[%s][%d] capacity_user = %lld\n",__FUNCTION__,__LINE__,\
	mmc->capacity_user);
	if (mmc->version >= MMC_VERSION_4_5)
		mmc->gen_cmd6_time = ext_csd[EXT_CSD_GENERIC_CMD6_TIME];

	/* The partition data may be non-zero but it is only
	 * effective if PARTITION_SETTING_COMPLETED is set in
	 * EXT_CSD, so ignore any data if this bit is not set,
	 * except for enabling the high-capacity group size
	 * definition (see below).
	 */
	part_completed = !!(ext_csd[EXT_CSD_PARTITION_SETTING] &
			    EXT_CSD_PARTITION_SETTING_COMPLETED);

	mmc->part_switch_time = ext_csd[EXT_CSD_PART_SWITCH_TIME];
	/* Some eMMC set the value too low so set a minimum */
	if (mmc->part_switch_time < MMC_MIN_PART_SWITCH_TIME && mmc->part_switch_time)
		mmc->part_switch_time = MMC_MIN_PART_SWITCH_TIME;

	/* store the partition info of emmc */
	mmc->part_support = ext_csd[EXT_CSD_PARTITIONING_SUPPORT];
	if ((ext_csd[EXT_CSD_PARTITIONING_SUPPORT] & PART_SUPPORT) ||
	    ext_csd[EXT_CSD_BOOT_MULT])
		mmc->part_config = ext_csd[EXT_CSD_PART_CONF];
	printf("[%s][%d]part_config=0x%x\n",__FUNCTION__,__LINE__,mmc->part_config);
	if (part_completed &&
	    (ext_csd[EXT_CSD_PARTITIONING_SUPPORT] & ENHNCD_SUPPORT))
		mmc->part_attr = ext_csd[EXT_CSD_PARTITIONS_ATTRIBUTE];

	mmc->capacity_boot = ext_csd[EXT_CSD_BOOT_MULT] << 17;

	mmc->capacity_rpmb = ext_csd[EXT_CSD_RPMB_MULT] << 17;

	for (i = 0; i < 4; i++) {
		int idx = EXT_CSD_GP_SIZE_MULT + i * 3;
		uint mult = (ext_csd[idx + 2] << 16) +
			(ext_csd[idx + 1] << 8) + ext_csd[idx];
		if (mult)
			has_parts = true;
		if (!part_completed)
			continue;
		mmc->capacity_gp[i] = mult;
		mmc->capacity_gp[i] *=
			ext_csd[EXT_CSD_HC_ERASE_GRP_SIZE];
		mmc->capacity_gp[i] *= ext_csd[EXT_CSD_HC_WP_GRP_SIZE];
		mmc->capacity_gp[i] <<= 19;
	}
	
	/*
	 * Host needs to enable ERASE_GRP_DEF bit if device is
	 * partitioned. This bit will be lost every time after a reset
	 * or power off. This will affect erase size.
	 */
	if (part_completed)
		has_parts = true;
	if ((ext_csd[EXT_CSD_PARTITIONING_SUPPORT] & PART_SUPPORT) &&
	    (ext_csd[EXT_CSD_PARTITIONS_ATTRIBUTE] & PART_ENH_ATTRIB))
		has_parts = true;
	if (has_parts) {
		err = mmc_switch(mmc, EXT_CSD_CMD_SET_NORMAL,
				 EXT_CSD_ERASE_GROUP_DEF, 1);

		if (err)
			goto error;

		ext_csd[EXT_CSD_ERASE_GROUP_DEF] = 1;
	}

	if (ext_csd[EXT_CSD_ERASE_GROUP_DEF] & 0x01) {
		/* Read out group size from ext_csd */
		mmc->erase_grp_size =
			ext_csd[EXT_CSD_HC_ERASE_GRP_SIZE] * 1024;
		/*
		 * if high capacity and partition setting completed
		 * SEC_COUNT is valid even if it is smaller than 2 GiB
		 * JEDEC Standard JESD84-B45, 6.2.4
		 */
		if (mmc->high_capacity && part_completed) {
			capacity = (ext_csd[EXT_CSD_SEC_CNT]) |
				(ext_csd[EXT_CSD_SEC_CNT + 1] << 8) |
				(ext_csd[EXT_CSD_SEC_CNT + 2] << 16) |
				(ext_csd[EXT_CSD_SEC_CNT + 3] << 24);
			capacity *= MMC_MAX_BLOCK_LEN;
			mmc->capacity_user = capacity;
		}
	}
	else {
		/* Calculate the group size from the csd value. */
		int erase_gsz, erase_gmul;

		erase_gsz = (mmc->csd[2] & 0x00007c00) >> 10;
		erase_gmul = (mmc->csd[2] & 0x000003e0) >> 5;
		mmc->erase_grp_size = (erase_gsz + 1)
			* (erase_gmul + 1);
	}
	
	mmc->wr_rel_set = ext_csd[EXT_CSD_WR_REL_SET];	

	return 0;
error:
	if (mmc->ext_csd) {
		free(mmc->ext_csd);
		mmc->ext_csd = NULL;
	}
	return err;
}

static int sd_get_capabilities(struct dwmci_host *mmc)
{
	int err;
	struct mmc_cmd cmd;
	ALLOC_CACHE_ALIGN_BUFFER(__be32, scr, 2);
	ALLOC_CACHE_ALIGN_BUFFER(__be32, switch_status, 16);
	struct mmc_data data;
	int timeout;

	mmc->card_caps = MMC_MODE_1BIT | MMC_CAP(MMC_LEGACY);

	/* Read the SCR to find out if this card supports higher speeds */
	cmd.cmdidx = MMC_CMD_APP_CMD;
	cmd.resp_type = MMC_RSP_R1;
	cmd.cmdarg = mmc->rca << 16;

	err = dwmci_send_cmd(mmc, &cmd, NULL);

	if (err)
		return err;

	cmd.cmdidx = SD_CMD_APP_SEND_SCR;
	cmd.resp_type = MMC_RSP_R1;
	cmd.cmdarg = 0;

	data.dest = (char *)scr;
	data.blocksize = 8;
	data.blocks = 1;
	data.flags = MMC_DATA_READ;

	err = mmc_send_cmd_retry(mmc, &cmd, &data, 3);

	if (err)
		return err;

	mmc->scr[0] = __be32_to_cpu(scr[0]);
	mmc->scr[1] = __be32_to_cpu(scr[1]);

	switch ((mmc->scr[0] >> 24) & 0xf) {
	case 0:
		mmc->version = SD_VERSION_1_0;
		break;
	case 1:
		mmc->version = SD_VERSION_1_10;
		break;
	case 2:
		mmc->version = SD_VERSION_2;
		if ((mmc->scr[0] >> 15) & 0x1)
			mmc->version = SD_VERSION_3;
		break;
	default:
		mmc->version = SD_VERSION_1_0;
		break;
	}

	if (mmc->scr[0] & SD_DATA_4BIT)
		mmc->card_caps |= MMC_MODE_4BIT;

	/* Version 1.0 doesn't support switching */
	if (mmc->version == SD_VERSION_1_0)
		return 0;

	timeout = 4;
	while (timeout--) {
		err = sd_switch(mmc, SD_SWITCH_CHECK, 0, 1,
				(u8 *)switch_status);

		if (err)
			return err;

		/* The high-speed function is busy.  Try again */
		if (!(__be32_to_cpu(switch_status[7]) & SD_HIGHSPEED_BUSY))
			break;
	}

	/* If high-speed isn't supported, we return */
	if (__be32_to_cpu(switch_status[3]) & SD_HIGHSPEED_SUPPORTED)
		mmc->card_caps |= MMC_CAP(SD_HS);

	return 0;
}

static int sd_set_card_speed(struct dwmci_host *mmc, enum bus_mode mode)
{
	int err;

	ALLOC_CACHE_ALIGN_BUFFER(uint, switch_status, 16);
	int speed;

	/* SD version 1.00 and 1.01 does not support CMD 6 */
	if (mmc->version == SD_VERSION_1_0)
		return 0;

	switch (mode) {
	case MMC_LEGACY:
		speed = UHS_SDR12_BUS_SPEED;
		break;
	case SD_HS:
		speed = HIGH_SPEED_BUS_SPEED;
		break;
	default:
		return -EINVAL;
	}

	err = sd_switch(mmc, SD_SWITCH_SWITCH, 0, speed, (u8 *)switch_status);
	if (err)
		return err;

	if (((__be32_to_cpu(switch_status[4]) >> 24) & 0xF) != speed)
		return -ENOTSUPP;

	return 0;
}

#ifdef SD_DISABLE_4BIT
static int sd_select_mode_and_width(struct dwmci_host *mmc, uint card_caps)
{
	return 0;
};

static int mmc_select_mode_and_width(struct dwmci_host *mmc, uint card_caps)
{
	return 0;
};

#else

static const struct mode_width_tuning mmc_modes_by_pref[] = {
	{
		.mode = MMC_HS_52,
		.widths = MMC_MODE_8BIT | MMC_MODE_4BIT | MMC_MODE_1BIT,
	},
	{
		.mode = MMC_HS,
		.widths = MMC_MODE_8BIT | MMC_MODE_4BIT | MMC_MODE_1BIT,
	},
	{
		.mode = MMC_LEGACY,
		.widths = MMC_MODE_8BIT | MMC_MODE_4BIT | MMC_MODE_1BIT,
	}
};
	
#define for_each_supported_width(caps, ddr, ecbv) \
		for (ecbv = ext_csd_bus_width;\
			ecbv < ext_csd_bus_width + ARRAY_SIZE(ext_csd_bus_width);\
			ecbv++) \
			if ((ddr == ecbv->is_ddr) && (caps & ecbv->cap))

	
#define for_each_mmc_mode_by_pref(caps, mwt) \
	for (mwt = mmc_modes_by_pref;\
	    mwt < mmc_modes_by_pref + ARRAY_SIZE(mmc_modes_by_pref);\
	    mwt++) \
		if (caps & MMC_CAP(mwt->mode))	
static const struct ext_csd_bus_width {
	uint cap;
	bool is_ddr;
	uint ext_csd_bits;
} ext_csd_bus_width[] = {
	{MMC_MODE_8BIT, true, EXT_CSD_DDR_BUS_WIDTH_8},
	{MMC_MODE_4BIT, true, EXT_CSD_DDR_BUS_WIDTH_4},
	{MMC_MODE_8BIT, false, EXT_CSD_BUS_WIDTH_8},
	{MMC_MODE_4BIT, false, EXT_CSD_BUS_WIDTH_4},
	{MMC_MODE_1BIT, false, EXT_CSD_BUS_WIDTH_1},
};	

static const struct mode_width_tuning sd_modes_by_pref[] = {
	{
		.mode = SD_HS,
		.widths = MMC_MODE_4BIT | MMC_MODE_1BIT,
		.speed = 50000000,
	},
	{
		.mode = MMC_LEGACY,
		.widths = MMC_MODE_4BIT | MMC_MODE_1BIT,
		.speed = 25000000,
	},
};

#define for_each_sd_mode_by_pref(caps, mwt) \
	for (mwt = sd_modes_by_pref;\
	     mwt < sd_modes_by_pref + ARRAY_SIZE(sd_modes_by_pref);\
	     mwt++) \
		if (caps & MMC_CAP(mwt->mode))

static inline int mmc_set_lowest_voltage(struct dwmci_host *mmc, enum bus_mode mode,
					 u32 allowed_mask)
{
	return 0;
}

static int bus_width(uint cap)
{
	if (cap == MMC_MODE_8BIT)
		return 8;
	if (cap == MMC_MODE_4BIT)
		return 4;
	if (cap == MMC_MODE_1BIT)
		return 1;
	printf("invalid bus witdh capability 0x%x\n", cap);
	return 0;
}
 
static int sd_read_ssr(struct dwmci_host *mmc)
{
	static const unsigned int sd_au_size[] = {
		0, 	 SZ_16K / 512,		 SZ_32K / 512,
		SZ_64K / 512,	 SZ_128K / 512, 	 SZ_256K / 512,
		SZ_512K / 512,  SZ_1M / 512,		 SZ_2M / 512,
		SZ_4M / 512,	 SZ_8M / 512,		 (SZ_8M + SZ_4M) / 512,
		SZ_16M / 512,	 (SZ_16M + SZ_8M) / 512, SZ_32M / 512,
		SZ_64M / 512,
	};
	int err, i;
	struct mmc_cmd cmd;
	ALLOC_CACHE_ALIGN_BUFFER(uint, ssr, 16);
	struct mmc_data data;
	unsigned int au, eo, et, es;

	cmd.cmdidx = MMC_CMD_APP_CMD;
	cmd.resp_type = MMC_RSP_R1;
	cmd.cmdarg = mmc->rca << 16;

	err = mmc_send_cmd_quirks(mmc, &cmd, NULL, MMC_QUIRK_RETRY_APP_CMD, 4);
	if (err)
		return err;

	cmd.cmdidx = SD_CMD_APP_SD_STATUS;
	cmd.resp_type = MMC_RSP_R1;
	cmd.cmdarg = 0;

	data.dest = (char *)ssr;
	data.blocksize = 64;
	data.blocks = 1;
	data.flags = MMC_DATA_READ;

	err = mmc_send_cmd_retry(mmc, &cmd, &data, 3);
	if (err)
		return err;

	for (i = 0; i < 16; i++)
		ssr[i] = be32_to_cpu(ssr[i]);

	au = (ssr[2] >> 12) & 0xF;
	if ((au <= 9) || (mmc->version == SD_VERSION_3)) {
		mmc->ssr.au = sd_au_size[au];
		es = (ssr[3] >> 24) & 0xFF;
		es |= (ssr[2] & 0xFF) << 8;
		et = (ssr[3] >> 18) & 0x3F;
		if (es && et) {
			eo = (ssr[3] >> 16) & 0x3;
			mmc->ssr.erase_timeout = (et * 1000) / es;
			mmc->ssr.erase_offset = eo * 1000;
		}
	} else {
		printf("Invalid Allocation Unit Size.\n");
	}

	return 0;
}

static int sd_select_bus_width(struct dwmci_host *mmc, int w)
{
	int err;
	struct mmc_cmd cmd;

	if ((w != 4) && (w != 1))
		return -EINVAL;

	cmd.cmdidx = MMC_CMD_APP_CMD;
	cmd.resp_type = MMC_RSP_R1;
	cmd.cmdarg = mmc->rca << 16;

	err = dwmci_send_cmd(mmc, &cmd, NULL);
	if (err)
		return err;

	cmd.cmdidx = SD_CMD_APP_SET_BUS_WIDTH;
	cmd.resp_type = MMC_RSP_R1;
	if (w == 4)
		cmd.cmdarg = 2;
	else if (w == 1)
		cmd.cmdarg = 0;
	err = dwmci_send_cmd(mmc, &cmd, NULL);
	if (err)
		return err;

	return 0;
}
 
static int sd_select_mode_and_width(struct dwmci_host *mmc, uint card_caps)
{
	int err;
	uint widths[] = {MMC_MODE_4BIT, MMC_MODE_1BIT};
	const struct mode_width_tuning *mwt;
	bool uhs_en = false;
	uint caps;

	printf("run here [%s][%d]. \n", __func__, __LINE__);

	/* Restrict card's capabilities by what the host can do */
	caps = card_caps & mmc->host_caps;

	if (!uhs_en)
		caps &= ~UHS_CAPS;

	for_each_sd_mode_by_pref(caps, mwt) {
		uint *w;
		if (test_speed != mwt->speed) {
			continue;
		}
		for (w = widths; w < widths + ARRAY_SIZE(widths); w++) {
			if (*w & caps & mwt->widths) {
				printf("trying mode %d width %d (at %d MHz)\n",
					 mwt->mode,
					 bus_width(*w),
					 mmc_mode2freq(mmc, mwt->mode) / 1000000);
				
				/* configure the bus width (card + host) */
				if (test_bus_width)
					err = sd_select_bus_width(mmc, test_bus_width);
				else
					err = sd_select_bus_width(mmc, bus_width(*w));
				if (err){
					printf("cfg bus-width err \n");
					goto error;
				}
				
				if (test_bus_width)
					mmc_set_bus_width(mmc, test_bus_width);
				else
					mmc_set_bus_width(mmc, bus_width(*w));

#ifndef FPGA				
				/* configure the bus mode (card) */
				err = sd_set_card_speed(mmc, mwt->mode);
				if (err){
					printf("cfg bus-mode err \n");
					goto error;
				}

				/* configure the bus mode (host) */
				mmc_select_mode(mmc, mwt->mode);
				mmc_set_clock(mmc, mmc->tran_speed,
						MMC_CLK_ENABLE);

				err = sd_read_ssr(mmc);
				if (err)
					printf("unable to read ssr\n");
#endif

				if (!err)
					return 0;
error:
				/* revert to a safer bus speed */
				mmc_select_mode(mmc, MMC_LEGACY);
				mmc_set_clock(mmc, mmc->tran_speed,
						MMC_CLK_ENABLE);
			}
		}
	}

	if (test_speed) {
		mmc_select_mode(mmc, MMC_LEGACY);
		mmc_set_clock(mmc, test_speed,
						MMC_CLK_ENABLE);
	}
	if (test_bus_width)
		mmc_set_bus_width(mmc, test_bus_width);
	else
		mmc_set_bus_width(mmc, 1);
	return 0;
	printf("run here [%s][%d]. \n", __func__, __LINE__);
	printf("unable to select a mode\n");
	return -ENOTSUPP;
};

static int mmc_set_card_speed(struct dwmci_host *mmc, enum bus_mode mode,
			      bool hsdowngrade)
{
	int err;
	int speed_bits;

	ALLOC_CACHE_ALIGN_BUFFER(u8, test_csd, MMC_MAX_BLOCK_LEN);

	switch (mode) {
	case MMC_HS:
	case MMC_HS_52:
	case MMC_DDR_52:
		speed_bits = EXT_CSD_TIMING_HS;
		break;
	case MMC_LEGACY:
		speed_bits = EXT_CSD_TIMING_LEGACY;
		break;
	default:
		return -EINVAL;
	}

	err = __mmc_switch(mmc, EXT_CSD_CMD_SET_NORMAL, EXT_CSD_HS_TIMING,
			   speed_bits, !hsdowngrade);
	if (err)
		return err;

	if ((mode == MMC_HS) || (mode == MMC_HS_52)) {
		/* Now check to see that it worked */
		err = mmc_send_ext_csd(mmc, test_csd);
		if (err)
			return err;

		/* No high-speed support */
		if (!test_csd[EXT_CSD_HS_TIMING])
			return -ENOTSUPP;
	}

	return 0;
}
static int mmc_read_and_compare_ext_csd(struct dwmci_host *mmc)
{
  int err;
  const u8 *ext_csd = mmc->ext_csd;
  ALLOC_CACHE_ALIGN_BUFFER(u8, test_csd, MMC_MAX_BLOCK_LEN);

  if (mmc->version < MMC_VERSION_4)
	  return 0;

  err = mmc_send_ext_csd(mmc, test_csd);
  if (err)
	  return err;

  /* Only compare read only fields */
  if (ext_csd[EXT_CSD_PARTITIONING_SUPPORT]
	  == test_csd[EXT_CSD_PARTITIONING_SUPPORT] &&
	  ext_csd[EXT_CSD_HC_WP_GRP_SIZE]
	  == test_csd[EXT_CSD_HC_WP_GRP_SIZE] &&
	  ext_csd[EXT_CSD_REV]
	  == test_csd[EXT_CSD_REV] &&
	  ext_csd[EXT_CSD_HC_ERASE_GRP_SIZE]
	  == test_csd[EXT_CSD_HC_ERASE_GRP_SIZE] &&
	  memcmp(&ext_csd[EXT_CSD_SEC_CNT],
		 &test_csd[EXT_CSD_SEC_CNT], 4) == 0)
	  return 0;

  return -EBADMSG;
}

static int mmc_select_mode_and_width(struct dwmci_host *mmc, uint card_caps)
{
	int err = 0;
	const struct mode_width_tuning *mwt;
	const struct ext_csd_bus_width *ecbw;

	/* Restrict card's capabilities by what the host can do */
	card_caps &= mmc->host_caps;

	/* Only version 4 of MMC supports wider bus widths */
	if (mmc->version < MMC_VERSION_4)
		return 0;

	if (!mmc->ext_csd) {
		printf("No ext_csd found!\n"); /* this should enver happen */
		return -ENOTSUPP;
	}
	
	mmc_set_clock(mmc, mmc->legacy_speed, MMC_CLK_ENABLE);

	for_each_mmc_mode_by_pref(card_caps, mwt) {
		for_each_supported_width(card_caps & mwt->widths,
					 mmc_is_mode_ddr(mwt->mode), ecbw) {
			enum mmc_voltage old_voltage;
			printf("trying mode %d width %d (at %d MHz)\n",
				mwt->mode,
				bus_width(ecbw->cap),
				mmc_mode2freq(mmc, mwt->mode) / 1000000);
			old_voltage = mmc->signal_voltage;
			err = mmc_set_lowest_voltage(mmc, mwt->mode,
						     MMC_ALL_SIGNAL_VOLTAGE);
			if (err)
				continue;

			/* configure the bus width (card + host) */
			err = mmc_switch(mmc, EXT_CSD_CMD_SET_NORMAL,
				    EXT_CSD_BUS_WIDTH,
				    ecbw->ext_csd_bits & ~EXT_CSD_DDR_FLAG);
			if (err)
				goto error;
			mmc_set_bus_width(mmc, bus_width(ecbw->cap));
			/* configure the bus speed (card) */
			err = mmc_set_card_speed(mmc, mwt->mode, false);
			if (err)
				goto error;

			/*
			 * configure the bus width AND the ddr mode
			 * (card). The host side will be taken care
			 * of in the next step
			 */
			if (ecbw->ext_csd_bits & EXT_CSD_DDR_FLAG) {
				err = mmc_switch(mmc,
						 EXT_CSD_CMD_SET_NORMAL,
						 EXT_CSD_BUS_WIDTH,
						 ecbw->ext_csd_bits);
				if (err)
					goto error;
			}

			/* configure the bus mode (host) */
			mmc_select_mode(mmc, mwt->mode);
			mmc_set_clock(mmc, mmc->tran_speed,
				      MMC_CLK_ENABLE);

			/* do a transfer to check the configuration */
			err = mmc_read_and_compare_ext_csd(mmc);
			if (!err)
				return 0;
error:
			mmc_set_signal_voltage(mmc, old_voltage);
			/* if an error occurred, revert to a safer bus mode */
			mmc_switch(mmc, EXT_CSD_CMD_SET_NORMAL,
				   EXT_CSD_BUS_WIDTH, EXT_CSD_BUS_WIDTH_1);
			mmc_select_mode(mmc, MMC_LEGACY);
			mmc_set_clock(mmc, mmc->legacy_speed, MMC_CLK_ENABLE);
			mmc_set_bus_width(mmc, 1);
		}
	}

	printf("unable to select a mode: %d\n", err);

	return -ENOTSUPP;
}
#endif

static int mmc_get_capabilities(struct dwmci_host *mmc)
{
	u8 *ext_csd = mmc->ext_csd;
	char cardtype;

	mmc->card_caps = MMC_MODE_1BIT | MMC_CAP(MMC_LEGACY);	


	/* Only version 4 supports high-speed */
	if (mmc->version < MMC_VERSION_4)
		return 0;

	if (!ext_csd) {
		printf("No ext_csd found!\n"); /* this should never happen */
		return -ENOTSUPP;
	}

	mmc->card_caps |= MMC_MODE_4BIT | MMC_MODE_8BIT;

	cardtype = ext_csd[EXT_CSD_CARD_TYPE];
	mmc->cardtype = cardtype;

	if (cardtype & EXT_CSD_CARD_TYPE_52) {
		if (cardtype & EXT_CSD_CARD_TYPE_DDR_52)
			mmc->card_caps |= MMC_MODE_DDR_52MHz;
		mmc->card_caps |= MMC_MODE_HS_52MHz;
	}
	if (cardtype & EXT_CSD_CARD_TYPE_26)
		mmc->card_caps |= MMC_MODE_HS;

	return 0;
}


static int mmc_startup(struct dwmci_host *mmc)
{
	int err, i;
	uint mult, freq;
	u64 cmult, csize;
	struct mmc_cmd cmd;
	/* Put the Card in Identify Mode */
	cmd.cmdidx = MMC_CMD_ALL_SEND_CID; /* cmd not supported in spi */
	cmd.resp_type = MMC_RSP_R2;
	cmd.cmdarg = 0;

	err = mmc_send_cmd_quirks(mmc, &cmd, NULL, MMC_QUIRK_RETRY_SEND_CID, 4);
	if (err)
		return err;

	memcpy(mmc->cid, cmd.response, 16);
	printf("[%s][%d] 0x%x,0x%x,0x%x,0x%x\n",__FUNCTION__,__LINE__,mmc->cid[0],mmc->cid[1],mmc->cid[2],mmc->cid[3]);
	
	/*
	 * For MMC cards, set the Relative Address.
	 * For SD cards, get the Relatvie Address.
	 * This also puts the cards into Standby State
	 */
	if (1) { /* cmd not supported in spi */
		cmd.cmdidx = SD_CMD_SEND_RELATIVE_ADDR; //cmd3
		cmd.cmdarg = mmc->rca << 16;
		cmd.resp_type = MMC_RSP_R6;

		err = dwmci_send_cmd(mmc, &cmd, NULL);

		if (err)
			return err;

		if (IS_SD(mmc))
			mmc->rca = (cmd.response[0] >> 16) & 0xffff;
	}
	printf("[%s][%d] rca = %d\n",__FUNCTION__,__LINE__,mmc->rca);

	/* 
	 * after cmd3 trans_mode, can switch to higher speed 
	 * sd_clk = 12Mhz for boot
	 * sd_clk = 25Mhz for asic
	 * sd_clk = 12MHz for fpga
	 * add_by clark.zhao 2025_0605
	 */ 
#ifdef FPGA
	mmc_set_clock(mmc, MMC_LEGACY_BOOT_SPEED, MMC_CLK_ENABLE);
#else
	mmc_set_clock(mmc, MMC_LEGACY_DEFAULT_SPEED, MMC_CLK_ENABLE);
#endif

	/* Get the Card-Specific Data */
	cmd.cmdidx = MMC_CMD_SEND_CSD; //cmd9
	cmd.resp_type = MMC_RSP_R2;
	cmd.cmdarg = mmc->rca << 16;
	err = dwmci_send_cmd(mmc, &cmd, NULL);

	if (err) {
		printf("[%s][%d] err = %d\n",__FUNCTION__,__LINE__,err);
		return err;
	}

	mmc->csd[0] = cmd.response[0];
	mmc->csd[1] = cmd.response[1];
	mmc->csd[2] = cmd.response[2];
	mmc->csd[3] = cmd.response[3];

	printf("rsp0 = 0x%x \n",cmd.response[0]);
	printf("rsp1 = 0x%x \n",cmd.response[1]);
	printf("rsp2 = 0x%x \n",cmd.response[2]);
	printf("rsp3 = 0x%x \n",cmd.response[3]);	

	if (mmc->version == MMC_VERSION_UNKNOWN) {
		int version = (cmd.response[0] >> 26) & 0xf;

		switch (version) {
		case 0:
			mmc->version = MMC_VERSION_1_2;
			break;
		case 1:
			mmc->version = MMC_VERSION_1_4;
			break;
		case 2:
			mmc->version = MMC_VERSION_2_2;
			break;
		case 3:
			mmc->version = MMC_VERSION_3;
			break;
		case 4:
			mmc->version = MMC_VERSION_4;
			break;
		default:
			mmc->version = MMC_VERSION_1_2;
			break;
		}
	}
	printf("[%s][%d] version = %d\n",__FUNCTION__,__LINE__,mmc->version);
	/* divide frequency by 10, since the mults are 10x bigger */
	freq = fbase[(cmd.response[0] & 0x7)];
	printf("[%s][%d] freq = %d\n",__FUNCTION__,__LINE__,freq);
	mult = multipliers[((cmd.response[0] >> 3) & 0xf)];

	mmc->legacy_speed = freq * mult;
	printf("[%s][%d] freq = %d\n",__FUNCTION__,__LINE__,mmc->legacy_speed);
	if (!mmc->legacy_speed)
		printf("TRAN_SPEED: reserved value");
	mmc_select_mode(mmc, MMC_LEGACY);

	mmc->dsr_imp = ((cmd.response[1] >> 12) & 0x1);
	mmc->read_bl_len = 1 << ((cmd.response[1] >> 16) & 0xf);
	if (IS_SD(mmc))
		mmc->write_bl_len = mmc->read_bl_len;
	else
		mmc->write_bl_len = 1 << ((cmd.response[3] >> 22) & 0xf);
	printf("[%s][%d] write_bl_len = %d,read_bl_len=%d\n",__FUNCTION__,__LINE__,\
	mmc->write_bl_len, mmc->read_bl_len);
	if (mmc->high_capacity) {
		csize = (mmc->csd[1] & 0x3f) << 16
			| (mmc->csd[2] & 0xffff0000) >> 16;
		cmult = 8;
	} else {
		csize = (mmc->csd[1] & 0x3ff) << 2
			| (mmc->csd[2] & 0xc0000000) >> 30;
		cmult = (mmc->csd[2] & 0x00038000) >> 15;
	}

	mmc->capacity_user = (csize + 1) << (cmult + 2);
	mmc->capacity_user *= mmc->read_bl_len;
	mmc->capacity_boot = 0;
	mmc->capacity_rpmb = 0;
	printf("[%s][%d] capacity_user = %lld\n",__FUNCTION__,__LINE__,\
	mmc->capacity_user);
	for (i = 0; i < 4; i++)
		mmc->capacity_gp[i] = 0;

	if (mmc->read_bl_len > MMC_MAX_BLOCK_LEN)
		mmc->read_bl_len = MMC_MAX_BLOCK_LEN;

	if (mmc->write_bl_len > MMC_MAX_BLOCK_LEN)
		mmc->write_bl_len = MMC_MAX_BLOCK_LEN;

	if ((mmc->dsr_imp) && (0xffffffff != mmc->dsr)) {
		cmd.cmdidx = MMC_CMD_SET_DSR;
		cmd.cmdarg = (mmc->dsr & 0xffff) << 16;
		cmd.resp_type = MMC_RSP_NONE;
		if (dwmci_send_cmd(mmc, &cmd, NULL))
			printf("MMC: SET_DSR failed\n");
	}

	/* Select the card, and put it into Transfer Mode */
	if (1) { /* cmd not supported in spi */
		cmd.cmdidx = MMC_CMD_SELECT_CARD;
		cmd.resp_type = MMC_RSP_R1;
		cmd.cmdarg = mmc->rca << 16;
		err = dwmci_send_cmd(mmc, &cmd, NULL);
		if (err) {
			printf("[%s][%d] err = %d\n",__FUNCTION__,__LINE__,err);
			return err;
		}
	}
	
	/*
	 * For SD, its erase group is always one sector
	 */
	mmc->erase_grp_size = 1;

	err = mmc_startup_v4(mmc);
	if (err)
		return err;
	
	err = mmc_set_capacity(mmc, mmc->hwpart);
	if (err)
		return err;
	if (IS_SD(mmc)) {
		err = sd_get_capabilities(mmc);
		if (err) {
			printf("[%s][%d] err = %d\n",__FUNCTION__,__LINE__,err);
			return err;
		}
		err = sd_select_mode_and_width(mmc, mmc->card_caps);
	} else {
		err = mmc_get_capabilities(mmc);
		if (err) {
			printf("[%s][%d] err = %d\n",__FUNCTION__,__LINE__,err);
			return err;
		}
		err = mmc_select_mode_and_width(mmc, mmc->card_caps);
	}
	
	if (err) {
		printf("[%s][%d] err = %d\n",__FUNCTION__,__LINE__,err);
		return err;
	}
	/* Fix the block length for DDR mode */
	if (mmc->ddr_mode) {
		mmc->read_bl_len = MMC_MAX_BLOCK_LEN;
		mmc->write_bl_len = MMC_MAX_BLOCK_LEN;
	}
	
	return 0;
}

/*
 * Modify EXT_CSD[177] which is BOOT_BUS_WIDTH
 * based on the passed in values for BOOT_BUS_WIDTH, RESET_BOOT_BUS_WIDTH
 * and BOOT_MODE.
 *
 * Returns 0 on success.
 */
int mmc_set_boot_bus_width(struct dwmci_host *mmc, u8 width, u8 reset, u8 mode)
{
	return mmc_switch(mmc, EXT_CSD_CMD_SET_NORMAL, EXT_CSD_BOOT_BUS_WIDTH,
			  EXT_CSD_BOOT_BUS_WIDTH_MODE(mode) |
			  EXT_CSD_BOOT_BUS_WIDTH_RESET(reset) |
			  EXT_CSD_BOOT_BUS_WIDTH_WIDTH(width));
}

/*
 * Modify EXT_CSD[179] which is PARTITION_CONFIG (formerly BOOT_CONFIG)
 * based on the passed in values for BOOT_ACK, BOOT_PARTITION_ENABLE and
 * PARTITION_ACCESS.
 *
 * Returns 0 on success.
 */
int mmc_set_part_conf(struct dwmci_host *mmc, u8 ack, u8 part_num, u8 access)
{
	int ret;
	u8 part_conf;

	part_conf = EXT_CSD_BOOT_ACK(ack) |
		    EXT_CSD_BOOT_PART_NUM(part_num) |
		    EXT_CSD_PARTITION_ACCESS(access);

	ret = mmc_switch(mmc, EXT_CSD_CMD_SET_NORMAL, EXT_CSD_PART_CONF,
			 part_conf);
	if (!ret)
		mmc->part_config = part_conf;
	
	return ret;
}

/*
 * Modify EXT_CSD[162] which is RST_n_FUNCTION based on the given value
 * for enable.  Note that this is a write-once field for non-zero values.
 *
 * Returns 0 on success.
 */
int mmc_set_rst_n_function(struct dwmci_host *mmc, u8 enable)
{
	return mmc_switch(mmc, EXT_CSD_CMD_SET_NORMAL, EXT_CSD_RST_N_FUNCTION,
			  enable);
}

static int mmc_complete_init(struct dwmci_host *mmc)
{
	int err = 0;

	mmc->init_in_progress = 0;
	if (mmc->op_cond_pending)
		err = mmc_complete_op_cond(mmc);

	if (!err)
		err = mmc_startup(mmc);
	if (err)
		mmc->has_init = 0;
	else
		mmc->has_init = 1;
	return err;
}

int mmc_init(struct dwmci_host *mmc)
{
	int err = 0;
	if (mmc->has_init)
		return 0;
	
	if (!mmc->init_in_progress)
		err = mmc_start_init(mmc);
	//return 0;
	if (!err)
		err = mmc_complete_init(mmc);
	if (err)
		printf("%s: %d\n", __func__, err);
	return err;
}

int sd_init(int argc, char * argv[])
{
	unsigned char sd_index = 0;

	sd_index = atoi(argv[1]);
	
	if(sd_index == 0){
		memset(&(g_mmc_host[0]),0,sizeof(struct dwmci_host));
		memset(&(g_mmc_cfg[0]),0,sizeof(struct mmc_config));
		g_mmc_host[0].sd_index = 0;
		g_mmc_cfg[0].voltages = MMC_VDD_32_33 | MMC_VDD_33_34 ;
		g_mmc_cfg[0].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_4BIT;
		g_mmc_cfg[0].f_max = 200000000;
		g_mmc_cfg[0].f_min = 200000;
		g_mmc_host[0].clock = 400000;
		g_mmc_host[0].ioaddr = (void *)MMC0_IO_ADDR;
		g_mmc_host[0].cfg = &(g_mmc_cfg[0]);
#ifdef SDMMC_FIFO_MODE		
		g_mmc_host[0].fifo_mode = 1;
#endif
	} else if (sd_index == 1){
		memset(&(g_mmc_host[1]),0,sizeof(struct dwmci_host));
		memset(&(g_mmc_cfg[1]),0,sizeof(struct mmc_config));
		g_mmc_host[1].sd_index = 1;
		g_mmc_cfg[1].voltages = MMC_VDD_32_33 | MMC_VDD_33_34 ;
		g_mmc_cfg[1].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_8BIT;
		g_mmc_cfg[1].f_max = 52000000;
		g_mmc_cfg[1].f_min = 200000;
		g_mmc_host[1].clock = 400000;
		g_mmc_host[1].ioaddr = (void *)MMC1_IO_ADDR;
		g_mmc_host[1].cfg = &(g_mmc_cfg[1]);
#ifdef SDMMC_FIFO_MODE				
		g_mmc_host[1].fifo_mode = 1;
#endif
	} else {
		printf("[sd%d] index err [%s][%d]\n",sd_index, __FUNCTION__,__LINE__);
		return 0;
	}

	dwmci_init(&(g_mmc_host[sd_index]));
	printf("[sd%d][%s][%d]\n",sd_index, __FUNCTION__,__LINE__);
	// mmc_set_clock(&(g_mmc_host[sd_index]), MMC_LEGACY_DEFAULT_SPEED, false);	/*  after init , sd_clk should by 400k, no need to set to 25MHz */
	mmc_set_bus_width(&(g_mmc_host[sd_index]), 1);
    return 0;
}

int sd_card_init(int argc, char * argv[])
{
	unsigned char sd_index = 0;
	int ret = 0;
	
	sd_index = atoi(argv[1]);
	test_speed = atoi(argv[2]);
	ret = mmc_init(&g_mmc_host[sd_index]);
	printf("[sd%d][%s][%d] ret = %d\n",sd_index,__FUNCTION__,__LINE__,ret);
err:
	return ret;
}

int sd_write_test(int argc, char * argv[])
{
	unsigned char sd_index = 0;
	unsigned char hwpart = 0;
	u32 start;
	u32 blkcnt;
	unsigned char * src = NULL;
	int i = 0;
	char original_part;
	int ret = 0;
	
	optind = 0;
	opterr = 0;
	optopt = 0;
	if (argc < 5) {
		printf("parameters error.\n");
		return -1;
	}

	sd_index = atoi(argv[1]);
	hwpart = atoi(argv[2]);
	start = atoi(argv[3]);
	blkcnt = atoi(argv[4]);

	original_part = g_mmc_host[sd_index].hwpart;

	if (hwpart > 2) {
		printf("[%s][%d] hwpart(%d) invaild\n",__FUNCTION__,__LINE__,hwpart);
		return -1;
	}
	src = malloc(blkcnt*g_mmc_host[sd_index].write_bl_len);
	if (!src) {
		printf("[%s][%d] malloc fail\n",__FUNCTION__,__LINE__);
		return -1;
	}
	for (i = 0; i < blkcnt*g_mmc_host[sd_index].write_bl_len; i++) {
		src[i] = i%256;//random()%256;
	}
	dump_mem(src,256);
	ret = mmc_bwrite(&g_mmc_host[sd_index],hwpart,start,blkcnt,(void*)src);
	if (ret == blkcnt) {
		printf("mmc_bwrite ok\n");
		g_sd_src = src;
		ret = 0;
	} else {
		printf("mmc_bwrite err\n");
		ret = -1;
	}
	return ret;
}

int sd_read_test(int argc, char * argv[])
{
	unsigned char sd_index = 0;
	unsigned char hwpart = 0;
	u32 start;
	u32 blkcnt;
	unsigned char * dst = NULL;
	int i = 0;
	int ret = 0;
	
	optind = 0;
	opterr = 0;
	optopt = 0;
	if (argc < 5) {
		printf("parameters error.\n");
		return -1;
	}
	sd_index = atoi(argv[1]);
	hwpart = atoi(argv[2]);
	start = atoi(argv[3]);
	blkcnt = atoi(argv[4]);
	if (hwpart > 2) {
		printf("[%s][%d] hwpart(%d) invaild\n",__FUNCTION__,__LINE__,hwpart);
		return -1;
	}
	dst = malloc(blkcnt*g_mmc_host[sd_index].read_bl_len);
	if (!dst) {
		printf("[%s][%d] malloc fail\n",__FUNCTION__,__LINE__);
		return -1;
	}
	ret = mmc_bread(&g_mmc_host[sd_index],hwpart,start,blkcnt,(void*)dst);
	if (ret == blkcnt) {
		printf("mmc_bread ok\n");
		if (!memcmp(g_sd_src,dst,blkcnt*g_mmc_host[sd_index].read_bl_len)) {
			printf("[%s][%d] memcmp ok \n",__FUNCTION__,__LINE__);
		}
		ret = 0;
	} else {
		printf("mmc_bread error\n");
		ret = -1;
	}
	free(dst);
	dst = NULL;
	if (g_sd_src) {
		free(g_sd_src);
		g_sd_src = NULL;
	}
	return 0;
}

int sd_init_for_loop(u32 sd_index)
{
	if(sd_index == 0){
		memset(&(g_mmc_host[0]),0,sizeof(struct dwmci_host));
		memset(&(g_mmc_cfg[0]),0,sizeof(struct mmc_config));
		g_mmc_host[0].sd_index = 0;
		g_mmc_cfg[0].voltages = MMC_VDD_32_33 | MMC_VDD_33_34 ;
#ifdef SDMMC_bootrom_not_cfg_pinmux_1line
		g_mmc_cfg[0].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_1BIT;
#else
	#ifdef SDMMC_host_cap_1line
		g_mmc_cfg[0].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_1BIT;
	#else
		g_mmc_cfg[0].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_4BIT;
	#endif 
#endif
		g_mmc_cfg[0].f_max = 200000000;
		g_mmc_cfg[0].f_min = 200000;
		g_mmc_host[0].clock = 400000;
		g_mmc_host[0].ioaddr = (void *)MMC0_IO_ADDR;
		g_mmc_host[0].cfg = &(g_mmc_cfg[0]);
#ifdef SDMMC_FIFO_MODE
sdmmc_fifo_mode_mark:
		g_mmc_host[0].fifo_mode = 1;
#endif
	} else if (sd_index == 1){
		memset(&(g_mmc_host[1]),0,sizeof(struct dwmci_host));
		memset(&(g_mmc_cfg[1]),0,sizeof(struct mmc_config));
		g_mmc_host[1].sd_index = 1;
		g_mmc_cfg[1].voltages = MMC_VDD_32_33 | MMC_VDD_33_34 ;

#ifdef SDMMC_bootrom_not_cfg_pinmux_1line
		g_mmc_cfg[1].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_1BIT;
#else	
	#ifdef SDMMC_host_cap_1line
		g_mmc_cfg[1].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_1BIT;
	#else
		#ifdef SDMMC_bootrom_sd0_eMMC_sd1_card_case
			g_mmc_cfg[1].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_4BIT;
		#else
			g_mmc_cfg[1].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_8BIT;
		#endif
	#endif 
#endif

		g_mmc_cfg[1].f_max = 52000000;
		g_mmc_cfg[1].f_min = 200000;
		g_mmc_host[1].clock = 400000;
		g_mmc_host[1].ioaddr = (void *)MMC1_IO_ADDR;
		g_mmc_host[1].cfg = &(g_mmc_cfg[1]);
#ifdef SDMMC_FIFO_MODE				
		g_mmc_host[1].fifo_mode = 1;
#endif
	} else {
		printf("[sd%d] index err [%s][%d]\n",sd_index, __FUNCTION__,__LINE__);
		return 0;
	}

	dwmci_init(&(g_mmc_host[sd_index]));
	printf("[sd%d][%s][%d]\n",sd_index, __FUNCTION__,__LINE__);
	// mmc_set_clock(&(g_mmc_host[sd_index]), MMC_LEGACY_DEFAULT_SPEED, false);	/*  after init , sd_clk should by 400k, no need to set to 25MHz */
	mmc_set_bus_width(&(g_mmc_host[sd_index]), 1);
    return 0;
}

int sd_card_init_for_loop(u32 sd_index)
{
	int ret = 0;

	ret = mmc_init(&g_mmc_host[sd_index]);
	printf("[sd%d][%s][%d] ret = %d\n",sd_index,__FUNCTION__,__LINE__,ret);
err:
	return ret;
}

int sd_write_test_for_loop(u32 sd_index, u32 start, u32 blkcnt, unsigned char * src)
{
	unsigned char hwpart = 0;
	int ret = 0;

	ret = mmc_bwrite(&g_mmc_host[sd_index],hwpart,start,blkcnt,src);
	if (ret == blkcnt) {
		printf("mmc_bwrite ok\n");
		ret = 0;
	} else {
		printf("mmc_bwrite err\n");
		ret = -1;
	}
	return ret;
}

int sd_read_test_for_loop(u32 sd_index, u32 start, u32 blkcnt, unsigned char * dst)
{
	unsigned char hwpart = 0;
	int i = 0;
	int ret = 0;
	
	ret = mmc_bread(&g_mmc_host[sd_index],hwpart,start,blkcnt, dst);
	if (ret == blkcnt) {
		printf("mmc_bread ok\n");
		ret = 0;
	} else {
		printf("mmc_bread error\n");
		ret = -1;
	}
	return 0;
}

int sd_boot_test(int argc, char * argv[])
{
	unsigned char sd_index = 0;
	
	sd_index = atoi(argv[1]);
	mmc_alt_boot_op(&g_mmc_host[sd_index]);
	return 0;
}

int sd_boot_enable(int argc, char * argv[])
{
	unsigned char sd_index = 0;
	unsigned char hwpart = 0;
	u32 access = 0;
	int i = 0;
	int ret = 0;
	
	optind = 0;
	opterr = 0;
	optopt = 0;
	
	if (argc < 4) {
		printf("parameters error.\n");
		return -1;
	}
	sd_index = atoi(argv[1]);
	hwpart = atoi(argv[2]);
	access = atoi(argv[3]);
	ret = mmc_set_part_conf(&g_mmc_host[sd_index],0,hwpart,access);
	return 0;
}

int sd_rd_ext_csd(int argc, char * argv[])
{
	unsigned char sd_index = 0;
	unsigned int index = 0;
	int ret = 0;
	u8 ext_csd[512] = {0};
	optind = 0;
	opterr = 0;
	optopt = 0;
	
	if (argc < 2) {
		printf("parameters error.\n");
		return -1;
	}
	sd_index = atoi(argv[1]);
	index = atoi(argv[2]);
	if (g_mmc_host[sd_index].ext_csd) {
		mmc_send_ext_csd(&g_mmc_host[sd_index],g_mmc_host[sd_index].ext_csd);
		printf("[%s][%d] ext_csd[%d]=0x%x\n",__FUNCTION__,__LINE__,index,g_mmc_host[sd_index].ext_csd[index]);
	} else {
		mmc_send_ext_csd(&g_mmc_host[sd_index],ext_csd);
		printf("[%s][%d] ext_csd[%d]=0x%x\n",__FUNCTION__,__LINE__,index,ext_csd[index]);
	}
	return 0;
}


#define MARCH_DEBUG 1           // Debug mode switch
#define HIGH_RELIABILITY 1      //extend bg
const u32 bg_patterns[] = {    //背景初始值
    0x00000000,  // All 0s
    0xFFFFFFFF,  // All 1s
    0x55555555,  // Checkerboard A (0101...)
    0xAAAAAAAA,   // Checkerboard B (1010...)
    0xCCCCCCCC,  // 11001100... (检测4位组耦合)
    0x33333333,  // 00110011... (互补组耦合)
    0x3C3C3C3C,  // 00111100... (半行列干扰)
    0x8172D9AC   // 伪随机数 (覆盖非线性故障)
};

// March C algorithm implementation
// Parameters:
//   base_addr: Start address of SDRAM to test (must be 4-byte aligned)
//   len:       Test length in bytes (automatically aligned to 4-byte multiple)
// Return value:
//   true: Test passed, false: Fault detected

u32 march_c_sdram_test(volatile u32* base_addr, u32 len) {
    // Address alignment check (SDRAM requires 32-bit access)
    if ((uintptr_t)base_addr % sizeof(u32) != 0) {
        #if MARCH_DEBUG
        printf("Error: Start address not aligned to 4-byte boundary\n");
        #endif
        return 1;
    }
    
    // Calculate number of 32-bit words (round down)
    u32 word_count = len / sizeof(u32);
    volatile u32* end_addr = base_addr + word_count;
    
    #if MARCH_DEBUG
    printf("Test range: 0x%x - 0x%x (%x words)\n", 
           (u32)base_addr, (u32)(end_addr - 1), word_count);
    #endif

    u32 bg_cnt = sizeof(bg_patterns)/sizeof(bg_patterns[0]);
    for (int bg = 0; bg < bg_cnt; bg++) {
        u32 p0 = bg_patterns[bg];         // 当前背景初始值
        u32 p1 = ~bg_patterns[bg];        // 当前背景互补值

        /*----------------------------------------*/
        /*                 Step 1: M0             */
        /* Ascending write 0 (↑ w0) - Initialize all cells to 0 */
        /*----------------------------------------*/
        #if MARCH_DEBUG
        printf("[M0] Ascending write 0...\n");
        #endif
        for (volatile u32* p = base_addr; p < end_addr; p++) {
            *p = p0;
        }

        /*----------------------------------------*/
        /*                 Step 2: M1             */
        /* Ascending read 0 write 1 (↑ r0, w1) - Detect stuck-at-0 faults */
        /*----------------------------------------*/
        #if MARCH_DEBUG
        printf("[M1] Ascending read 0 write 1...\n");
        #endif
        for (volatile u32* p = base_addr; p < end_addr; p++) {
            if (*p != p0) {  // r0 check
                #if MARCH_DEBUG
                printf("Fault @0x%x: Expected 0x00000000, Read 0x%x (M1 phase)\n", 
                    (u32)p, *p);
                #endif
                return 1;
            }
            *p = p1;  // w1 operation
        }

        /*----------------------------------------*/
        /*                 Step 3: M2             */
        /* Ascending read 1 write 0 (↑ r1, w0) - Detect stuck-at-1 faults */
        /*----------------------------------------*/
        #if MARCH_DEBUG
        printf("[M2] Ascending read 1 write 0...\n");
        #endif
        for (volatile u32* p = base_addr; p < end_addr; p++) {
            if (*p != p1) {  // r1 check
                #if MARCH_DEBUG
                printf("Fault @0x%x: Expected 0xFFFFFFFF, Read 0x%x (M2 phase)\n", 
                    (u32)p, *p);
                #endif
                return 1;
            }
            *p = p0;  // w0 operation
        }

        /*----------------------------------------*/
        /*                 Step 4: M3             */
        /* Descending read 0 write 1 (↓ r0, w1) - Detect transition faults */
        /*----------------------------------------*/
        #if MARCH_DEBUG
        printf("[M3] Descending read 0 write 1...\n");
        #endif
        for (volatile u32* p = end_addr - 1; p >= base_addr; p--) {
            if (*p != p0) {  // r0 check
                #if MARCH_DEBUG
                printf("Fault @0x%x: Expected 0x00000000, Read 0x%x (M3 phase)\n", 
                    (u32)p, *p);
                #endif
                return 1;
            }
            *p = p1;  // w1 operation
        }

        /*----------------------------------------*/
        /*                 Step 5: M4             */
        /* Descending read 1 write 0 (↓ r1, w0) - Detect address decoding faults */
        /*----------------------------------------*/
        #if MARCH_DEBUG
        printf("[M4] Descending read 1 write 0...\n");
        #endif
        for (volatile u32* p = end_addr - 1; p >= base_addr; p--) {
            if (*p != p1) {  // r1 check
                #if MARCH_DEBUG
                printf("Fault @0x%x: Expected 0xFFFFFFFF, Read 0x%x (M4 phase)\n", 
                    (u32)p, *p);
                #endif
                return 1;
            }
            *p = p0;  // w0 operation
        }

        /*----------------------------------------*/
        /*                 Step 6: M5             */
        /* Descending read 0 (↓ r0) - Verify final state & data retention */
        /*----------------------------------------*/
        #if MARCH_DEBUG
        printf("[M5] Descending read 0...\n");
        #endif
        for (volatile u32* p = end_addr - 1; p >= base_addr; p--) {
            if (*p != p0) {  // r0 check
                #if MARCH_DEBUG
                printf("Fault @0x%x: Expected 0x00000000, Read 0x%x (M5 phase)\n", 
                    (u32)p, *p);
                #endif
                return 1;
            }
        }
    }

    #if MARCH_DEBUG
    printf("Test passed!\n");
    #endif
    return 0;
}

int my_memcmp(const void* s1, const void* s2, u32 n) 
{
    // check input
	u32 i;

    assert(s1 && s2 || n == 0);
    
    const unsigned char* p1 = (const unsigned char*)s1;
    const unsigned char* p2 = (const unsigned char*)s2;
    
    for (i = 0; i < n; i++) {
        if (p1[i] != p2[i]) {
            printf("Mismatch , src-buf: 0x%x, dst-buf: 0x%x, byte-offset:%d, %x, %x \n", 
                   (u32)(s1), (u32)(s2), i, p1[i], p2[i]);
            return (int)(p1[i] - p2[i]); 
        }
    }
    return 0;
}

int my_meminit_word(const void* s1, u32 init_val, u32 n) 
{
    // check input
	u32 i;
	u32 *p;

	p = (u32 *)s1;
	for(i=0; i< n/4; i++){
		*p = init_val + i *1;
		p++;
	}
}

int my_memcmp_word(const void* s1, const void* s2, u32 n) 
{
    // check input
	u32 i;

    assert(s1 && s2 || n == 0);
    
    u32 *p1 = (u32*)s1;
    u32 *p2 = (u32*)s2;
	n = n/4;
    
    for (i = 0; i < n; i++) {
        if (p1[i] != p2[i]) {
            printf("Mismatch , src: 0x%x, dst: 0x%x, byte-offset: %d, 0x%x, 0x%x \n", 
                   (u32)(s1), (u32)(s2), i*4, p1[i], p2[i]);
            return (int)(p1[i] - p2[i]); 
        }
    }
    return 0;
}


int sd_loop_test(int argc, char * argv[])
{
	unsigned char sd_index = 0;
	u32 loop = 0;
	u32 i;
	u32 start;
	u32 blkcnt;
	u32 test_max_blkcnt;
	u32 test_buf_size;
	u32 test_max_lba_addr;
	u32 loop_i;
	u32 ret;
	u32 data_temp;

	ret = 0;
	unsigned char * src = NULL;
	unsigned char * dst = NULL;

	sd_index = atoi(argv[1]);
	loop = atoi(argv[2]);
	test_speed = atoi(argv[3]);
	if (argc == 5)
		test_bus_width = atoi(argv[4]);
	else
		test_bus_width = 0;
	printf("sd%d loop%d test start =====================================\n", sd_index, loop);

	test_max_lba_addr = 0x100000;
	test_max_blkcnt = 0x20;
	test_buf_size = 0x200 * test_max_blkcnt;

	src = malloc(test_buf_size);
	if (!src) {
		printf("[%s][%d] src malloc fail\n",__FUNCTION__,__LINE__);
		return -1;
	}
	dst = malloc(test_buf_size);
	if (!dst) {
		printf("[%s][%d] dst malloc fail\n",__FUNCTION__,__LINE__);
		return -1;
	}

	//data_init
	my_meminit_word(src, 0x5ac39600, test_buf_size );

	for(loop_i = 0; loop_i < loop; loop_i ++) {

		start = 1000;
		blkcnt =0x10;
		// start = random() % test_max_lba_addr + 0x4;	//after 2k
		// blkcnt= random() % test_max_blkcnt;
		printf("loop%d start lba: 0x%x, blkcnt: 0x%x -------------------------\n", loop_i+1, start, blkcnt);
		#if 1
		ret = sd_init_for_loop(sd_index);
		if(ret){
			printf("[%s][%d] err \n",__FUNCTION__,__LINE__);
			goto _fun_exit;
		}

		ret = sd_card_init_for_loop(sd_index);
		if(ret){
			printf("[%s][%d] err \n",__FUNCTION__,__LINE__);
			goto _fun_exit;
		}
		#endif
		ret = sd_write_test_for_loop(sd_index, start, blkcnt, src);   
		if(ret){
			printf("[%s][%d] err \n",__FUNCTION__,__LINE__);
			goto _fun_exit;
		}

		ret = sd_read_test_for_loop(sd_index, start, blkcnt, dst);
		if(ret){
			printf("[%s][%d] err \n",__FUNCTION__,__LINE__);
			goto _fun_exit;
		}

		//data_cmp
		if (my_memcmp_word(src,dst,blkcnt*g_mmc_host[sd_index].read_bl_len)) {
			printf("[%s][%d] memcmp err \n",__FUNCTION__,__LINE__);

#ifdef SDMMC_DEBUG_Halt
			//just for debug here
			// while(1){
			// 	;
			// }
#endif			
			goto _fun_exit;
		}
		else {
			printf("src %x, dst%x len %x, memcmp pass.  \n", (u32)src, (u32)dst, blkcnt*g_mmc_host[sd_index].read_bl_len);
		}
		
		//data_clear
		// for (i = 0; i < test_buf_size; i= i+1) {
		// 	if(i< 0x200){
		// 		printf("dst data is : %x  \n", dst[i]);
		// 	}
		// }
		for (i = 0; i < test_buf_size; i++) {
			dst[i] = 0;
		}
	}

_fun_exit:

	//free
	free(src);
	src = NULL;

	free(dst);
	dst = NULL;
}

u32 sdc_reg_rw_table[][7]= 
{	
	//addr, mask, 	   defatult, w_0xf_rb,   w_0x0_rb,  w_0x5_rb;  w_0xa_rb	
	{0x00, 0x03001870, 0x01000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	{0x04, 0x00000001, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	{0x08, 0x000000ff, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	// {0x0c, 0xffffffff, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x10, 0x00010001, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x14, 0xffffffff, 0xffffff40,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x18, 0x00010001, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x1c, 0x0000ffff, 0x00000200,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x20, 0xffffffff, 0x00000200,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	{0x24, 0x0001ffff, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	{0x28, 0xffffffff, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	// {0x2c, 0xffffffff, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x30, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x34, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x38, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x3c, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x40, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	{0x44, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	{0x48, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	{0x4c, 0x7fff0fff, 0x01ff0000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x50, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x54, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x58, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x5c, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x60, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	{0x64, 0x00ffffff, 0x00ffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	{0x68, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},	
	{0x6c, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	// {0x70, 0xffffffff, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x74, 0x00010000, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x78, 0x00000001, 0x00000001,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	// {0x7c, 0xffffffff, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x80, 0x000000fe, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x84, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x88, 0xffffffff, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x8c, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x90, 0x00000337, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x94, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x98, 0x00000000, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	// {0x9c, 0xffffffff, 0xffffffff,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x100, 0x0fff000f, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x110, 0x00000003, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x114, 0x00000007, 0x00000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa},
	{0x120, 0x01010101, 0x01000000,0xffffffff,0x00000000,0x55555555,0xaaaaaaaa}
};

int sd_reg_rw(int argc, char * argv[])
{
	struct dwmci_host *host;
	u32 reg_offset;
	u32 reg_temp;
	u32 mask;
	u32 expect_val;
	u32 test_reg_cnt;
	u32 i;
	u32 ret;
	u32 sd_index;

	sd_index = atoi(argv[1]);
	test_reg_cnt = sizeof(sdc_reg_rw_table)/sizeof(sdc_reg_rw_table[0]);

	if(sd_index == 0){
		memset(&(g_mmc_host[0]),0,sizeof(struct dwmci_host));
		memset(&(g_mmc_cfg[0]),0,sizeof(struct mmc_config));
		g_mmc_host[0].sd_index = 0;
		g_mmc_cfg[0].voltages = MMC_VDD_32_33 | MMC_VDD_33_34 ;
		g_mmc_cfg[0].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_4BIT;
		g_mmc_cfg[0].f_max = 200000000;
		g_mmc_cfg[0].f_min = 200000;
		g_mmc_host[0].clock = 400000;
		g_mmc_host[0].ioaddr = (void *)MMC0_IO_ADDR;
		g_mmc_host[0].cfg = &(g_mmc_cfg[0]);
	} else if (sd_index == 1){
		memset(&(g_mmc_host[1]),0,sizeof(struct dwmci_host));
		memset(&(g_mmc_cfg[1]),0,sizeof(struct mmc_config));
		g_mmc_host[1].sd_index = 1;
		g_mmc_cfg[1].voltages = MMC_VDD_32_33 | MMC_VDD_33_34 ;
		g_mmc_cfg[1].host_caps |= MMC_MODE_HS | MMC_MODE_HS_52MHz | MMC_MODE_8BIT;
		g_mmc_cfg[1].f_max = 52000000;
		g_mmc_cfg[1].f_min = 200000;
		g_mmc_host[1].clock = 400000;
		g_mmc_host[1].ioaddr = (void *)MMC1_IO_ADDR;
		g_mmc_host[1].cfg = &(g_mmc_cfg[1]);
	} else {
		printf("[sd%d] index err [%s][%d]\n",sd_index, __FUNCTION__,__LINE__);
		return 0;
	}	

	host = &(g_mmc_host[sd_index]);

	/* cfg sdmmc module clk_en */
	hc_sys_mmc_clk_disable(host, 0);	//register is def as 'dis', set 0 will support clk for sdmmc 

	/* cfg sdmmc module reset; add_by clark.zhao 2025_0521 */
	hc_sys_mmc_module_reset_sel(host, 0);
	hc_sys_mmc_module_reset_sel(host, 1);	//reset
	hc_sys_mmc_module_reset_sel(host, 0);	//release-reset

	/* 
	 * regiter rw test start  ----------------------------------------------------------------
	*/
	
	//read default val
	for (i = 0; i < test_reg_cnt; i++) {
		reg_offset = sdc_reg_rw_table[i][0];
		mask = sdc_reg_rw_table[i][1];
		expect_val = sdc_reg_rw_table[i][2];

		reg_temp = dwmci_readl(host, reg_offset);
		if ( (reg_temp & mask) !=  ( expect_val & mask)) {
			printf ("[sd%d] reg_defalt_err: reg-offset %x, expect %x , result %x, xor %x \n",sd_index, reg_offset, (expect_val & mask), (reg_temp & mask), ((expect_val & mask) ^ (reg_temp & mask)) );
			ret = 1;
			continue;
		}
	}

	//write_oxf_rb
	for (i = 0; i < test_reg_cnt; i++) {
		reg_offset = sdc_reg_rw_table[i][0];
		mask = sdc_reg_rw_table[i][1];
		expect_val = sdc_reg_rw_table[i][3];

		if (reg_offset == 0x2c) {
			dwmci_writel(host, reg_offset, 0x7fffffff);
		}
		else {
			dwmci_writel(host, reg_offset, 0xffffffff);
		}
		
		reg_temp = dwmci_readl(host, reg_offset);
		if ( (reg_temp & mask) !=  (expect_val & mask)) {
			printf ("[sd%d] reg_w_0xf_rb_err: reg-offset %x, expect %x , result %x, xor %x \n",sd_index, reg_offset, expect_val & mask, reg_temp & mask, ((expect_val & mask) ^ (reg_temp & mask)) );
			ret = 1;
			continue;
		}
	}

	//write_ox0_rb
	for (i = 0; i < test_reg_cnt; i++) {
		reg_offset = sdc_reg_rw_table[i][0];
		mask = sdc_reg_rw_table[i][1];
		expect_val = sdc_reg_rw_table[i][4];

		dwmci_writel(host, reg_offset, 0);

		reg_temp = dwmci_readl(host, reg_offset);
		if ( (reg_temp & mask) !=  (expect_val & mask)) {
			printf ("[sd%d] reg_w_0x0_rb_err: reg-offset %x, expect %x , result %x, xor %x \n",sd_index, reg_offset, expect_val & mask, reg_temp & mask, ((expect_val & mask) ^ (reg_temp & mask)) );
			ret = 1;
			continue;
		}
	}

	//write_ox5_rb
	for (i = 0; i < test_reg_cnt; i++) {
		reg_offset = sdc_reg_rw_table[i][0];
		mask = sdc_reg_rw_table[i][1];
		expect_val = sdc_reg_rw_table[i][5];

		dwmci_writel(host, reg_offset, 0x55555555);

		reg_temp = dwmci_readl(host, reg_offset);
		if ( (reg_temp & mask) !=  (expect_val & mask)) {
			printf ("[sd%d] reg_w_0x5_rb_err: reg-offset %x, expect %x , result %x, xor %x \n",sd_index, reg_offset, expect_val & mask, reg_temp & mask, ((expect_val & mask) ^ (reg_temp & mask)) );
			ret = 1;
			continue;
		}
	}	

	//write_oxa_rb
	for (i = 0; i < test_reg_cnt; i++) {
		reg_offset = sdc_reg_rw_table[i][0];
		mask = sdc_reg_rw_table[i][1];
		expect_val = sdc_reg_rw_table[i][6];

		if (reg_offset == 0x2c) {
			dwmci_writel(host, reg_offset, 0x2aaaaaaa);
		}
		else {
			dwmci_writel(host, reg_offset, 0xaaaaaaaa);
		}
		
		reg_temp = dwmci_readl(host, reg_offset);
		if ( (reg_temp & mask) !=  (expect_val & mask)) {
			printf ("[sd%d] reg_w_0xa_rb_err: reg-offset %x, expect %x , result %x, xor %x \n",sd_index, reg_offset, expect_val & mask, reg_temp & mask, ((expect_val & mask) ^ (reg_temp & mask)) );
			ret = 1;
			continue;
		}
	}
	
_fun_exit:
	return ret;
}

CONSOLE_CMD(sd, NULL, sd_entry, CONSOLE_CMD_MODE_SELF, "enter sd test utilities")
CONSOLE_CMD(sd_init,"sd",sd_init,CONSOLE_CMD_MODE_SELF,"sd_init sdc_index")
CONSOLE_CMD(sd_card_init,"sd",sd_card_init,CONSOLE_CMD_MODE_SELF,"sd_card_init sdc_index")
CONSOLE_CMD(sd_write,"sd",sd_write_test,CONSOLE_CMD_MODE_SELF,"sd_write sdc_index hwpart start blkcnt")
CONSOLE_CMD(sd_read,"sd",sd_read_test,CONSOLE_CMD_MODE_SELF,"sd_read sdc_index hwpart start blkcnt")
CONSOLE_CMD(sd_boot_en,"sd",sd_boot_enable,CONSOLE_CMD_MODE_SELF,"sd_boot_en sdc_index hwpart access")
CONSOLE_CMD(sd_boot,"sd",sd_boot_test,CONSOLE_CMD_MODE_SELF,"sd_boot_test sdc_index")
CONSOLE_CMD(rd_ext_csd,"sd",sd_rd_ext_csd,CONSOLE_CMD_MODE_SELF,"rd_ext_csd sdc_index ext_csd_index")
CONSOLE_CMD(sd_loop,"sd",sd_loop_test,CONSOLE_CMD_MODE_SELF,"sd_loop_test sdc_index loop_cnt")
CONSOLE_CMD(sd_p02,"sd",sd_reg_rw,CONSOLE_CMD_MODE_SELF,"sd_p02 sdc_index")