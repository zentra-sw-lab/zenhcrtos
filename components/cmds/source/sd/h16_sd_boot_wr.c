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
#include "dw_mmc_boot.h"

struct dwmci_host g_mmc_host;
static unsigned char *g_sd_src = NULL; 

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
	uint voltages = MMC_VDD_32_33 | MMC_VDD_33_34;
	cmd.cmdidx = MMC_CMD_SEND_OP_COND;
	cmd.resp_type = MMC_RSP_R3;
	cmd.cmdarg = 0;
	if (use_arg)
		cmd.cmdarg = OCR_HCS |
			(voltages &
			(host->ocr & OCR_VOLTAGE_MASK)) |
			(host->ocr & OCR_ACCESS_MODE);

	err = dwmci_send_cmd(host, &cmd, NULL);
	if (err)
		return err;
	host->ocr = cmd.response[0];
	return 0;
}

static int mmc_send_if_cond(struct dwmci_host *mmc)
{
	struct mmc_cmd cmd;
	int err;

	cmd.cmdidx = SD_CMD_SEND_IF_COND;
	/* We set the bit if the host supports voltages between 2.7 and 3.6 V */
	cmd.cmdarg = ((MMC_VDD_32_33 | MMC_VDD_33_34 & 0xff8000) != 0) << 8 | 0xaa;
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
		cmd.cmdarg = (MMC_VDD_32_33 | MMC_VDD_33_34 & 0xff8000);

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

static int mmc_send_status(struct dwmci_host *mmc, unsigned int *status)
{
  struct mmc_cmd cmd;
  int ret;

  cmd.cmdidx = MMC_CMD_SEND_STATUS;
  cmd.resp_type = MMC_RSP_R1;
  cmd.cmdarg = mmc->rca << 16;

  ret = mmc_send_cmd_retry(mmc, &cmd, NULL, 4);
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

static int mmc_set_clock(struct dwmci_host *mmc, uint clock, bool disable)
{
	if (!disable) {
		if (clock > MMC_CFG_FRE_MAX)
			clock = MMC_CFG_FRE_MAX;

		if (clock < MMC_CFG_FRE_MIN)
			clock = MMC_CFG_FRE_MIN;
	}

	mmc->clock = clock;
	mmc->clk_disable = disable;

	printf("clock is %s (%dHz)\n", disable ? "disabled" : "enabled", clock);

	return dwmci_set_ios(mmc);
}

static int mmc_set_bus_width(struct dwmci_host *mmc, uint width)
{
	#ifndef BUS_WIDTH_FORCE_1BIT
	mmc->bus_width = width;
	#endif
	return dwmci_set_ios(mmc);
}

static void mmc_set_initial_state(struct dwmci_host *mmc)
{
	int err;

	/* First try to set 3.3V. If it fails set to 1.8V */
	//mmc_select_mode(mmc, MMC_LEGACY);
	mmc_set_bus_width(mmc, 1);
	mmc_set_clock(mmc, 0, MMC_CLK_ENABLE);
}

int mmc_get_op_cond(struct dwmci_host *mmc, bool quiet)
{
	int err = 0;
	if (mmc->has_init)
		return 0;
retry:
	mmc_set_initial_state(mmc);

	/* Reset the Card */
	err = mmc_go_idle(mmc);

	if (err)
		return err;

		/* Test for SD version 2 */
	err = mmc_send_if_cond(mmc);
	
	
	err = sd_send_op_cond(mmc, false);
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

	mmc->hwpart = 0;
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

   if (dwmci_send_cmd(mmc, &cmd, &data))
	   return 0;
   if (blkcnt > 1) {
	   if (mmc_send_stop_transmission(mmc, false)) {
		   printf("mmc fail to send stop cmd\n");
		   return 0;
	   }
   }

   return blkcnt;
}
#ifdef SUPPORT_WR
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
		return 0;
	}

	/* SPI multiblock writes terminate using a special
	* token, not a STOP_TRANSMISSION request.
	*/
	if (blkcnt > 1) {
		cmd.cmdidx = MMC_CMD_STOP_TRANSMISSION;
		cmd.cmdarg = 0;
		cmd.resp_type = MMC_RSP_R1b;
		if (dwmci_send_cmd(mmc, &cmd, NULL)) {
			printf("mmc fail to send stop cmd\n");
			return 0;
		}
	}

	/* Waiting for the ready status */
	if (mmc_poll_for_busy(mmc, timeout_ms))
		return 0;

	return blkcnt;
}
#endif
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

	b_max = CONFIG_SYS_MMC_MAX_BLK_COUNT;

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
	  if (!IS_SD(mmc)) {
		  err = mmc_switch_part(mmc, hwpart);
		  if (err < 0)
			  return 0;
	  }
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
	if ((ext_csd[EXT_CSD_PARTITIONING_SUPPORT] & PART_SUPPORT) ||
	    ext_csd[EXT_CSD_BOOT_MULT])
		mmc->part_config = ext_csd[EXT_CSD_PART_CONF];

	mmc->capacity_boot = ext_csd[EXT_CSD_BOOT_MULT] << 17;

	//mmc->capacity_rpmb = ext_csd[EXT_CSD_RPMB_MULT] << 17;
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

	return 0;
error:
	if (mmc->ext_csd) {
		free(mmc->ext_csd);
		mmc->ext_csd = NULL;
	}
	return err;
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
		cmd.cmdidx = SD_CMD_SEND_RELATIVE_ADDR;
		cmd.cmdarg = mmc->rca << 16;
		cmd.resp_type = MMC_RSP_R6;

		err = dwmci_send_cmd(mmc, &cmd, NULL);

		if (err)
			return err;

		if (IS_SD(mmc))
			mmc->rca = (cmd.response[0] >> 16) & 0xffff;
	}
	printf("[%s][%d]rca=0x%x\n",__FUNCTION__,__LINE__,mmc->rca);
	cmd.cmdidx = MMC_CMD_SEND_CSD;
	if (IS_SD(mmc)) 
		cmd.resp_type = MMC_RSP_R2 | MMC_CMD_AC;
	else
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
	printf("[%s][%d] freq = %d\n",__FUNCTION__,__LINE__,MMC_LEGACY_DEFAULT_SPEED);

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
	printf("[%s][%d] capacity_user = %lld\n",__FUNCTION__,__LINE__,\
	mmc->capacity_user);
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
	cmd.cmdidx = MMC_CMD_SELECT_CARD;
	cmd.resp_type = MMC_RSP_R1;
	cmd.cmdarg = mmc->rca << 16;
	err = dwmci_send_cmd(mmc, &cmd, NULL);
	if (err) {
		printf("[%s][%d] err = %d\n",__FUNCTION__,__LINE__,err);
		return err;
	}

	err = mmc_startup_v4(mmc);
	if (err)
		return err;
	
	err = mmc_set_capacity(mmc, mmc->hwpart);
	if (err)
		return err;
	mmc_set_clock(mmc, MMC_LEGACY_DEFAULT_SPEED, false);
	mmc_set_bus_width(mmc, 1);
	return 0;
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

	if (!err)
		err = mmc_complete_init(mmc);
	if (err)
		printf("%s: err %d\n", __func__, err);
	return err;
}


int sd_init(int argc, char * argv[])
{
	memset(&g_mmc_host,0,sizeof(struct dwmci_host));	
	dwmci_init(&g_mmc_host);
	printf("[%s][%d]\n",__FUNCTION__,__LINE__);
	mmc_set_clock(&g_mmc_host, MMC_CFG_FRE_MIN, false);
	mmc_set_bus_width(&g_mmc_host, 1);
    return 0;
}

int sd_cmd_send(int argc, char * argv[])
{
	int ret = 0;
	ret = mmc_init(&g_mmc_host);
	printf("[%s][%d] ret = %d\n",__FUNCTION__,__LINE__,ret);
err:
	return ret;
}
#if 1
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
#endif
#ifdef SUPPORT_WR
int sd_write_test(int argc, char * argv[])
{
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
	if (argc < 4) {
		printf("parameters error.\n");
		return -1;
	}
	original_part = g_mmc_host.hwpart;
	hwpart = atoi(argv[1]);
	start = atoi(argv[2]);
	blkcnt = atoi(argv[3]);
	if (hwpart > 2) {
		printf("[%s][%d] hwpart(%d) invaild\n",__FUNCTION__,__LINE__,hwpart);
		return -1;
	}
	src = malloc(blkcnt*g_mmc_host.write_bl_len);
	if (!src) {
		printf("[%s][%d] malloc fail\n",__FUNCTION__,__LINE__);
		return -1;
	}
	for (i = 0; i < blkcnt*g_mmc_host.write_bl_len; i++) {
		src[i] = random()%256;
	}
	dump_mem(src,256);
	ret = mmc_bwrite(&g_mmc_host,hwpart,start,blkcnt,(void*)src);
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
#endif
int sd_read_test(int argc, char * argv[])
{
	unsigned char hwpart = 0;
	u32 start;
	u32 blkcnt;
	unsigned char * dst = NULL;
	int i = 0;
	int ret = 0;
	
	optind = 0;
	opterr = 0;
	optopt = 0;
	if (argc < 4) {
		printf("parameters error.\n");
		return -1;
	}
	hwpart = atoi(argv[1]);
	start = atoi(argv[2]);
	blkcnt = atoi(argv[3]);
	if (hwpart > 2) {
		printf("[%s][%d] hwpart(%d) invaild\n",__FUNCTION__,__LINE__,hwpart);
		return -1;
	}
	dst = malloc(blkcnt*g_mmc_host.read_bl_len);
	if (!dst) {
		printf("[%s][%d] malloc fail\n",__FUNCTION__,__LINE__);
		return -1;
	}
	ret = mmc_bread(&g_mmc_host,hwpart,start,blkcnt,(void*)dst);
	dump_mem(dst,256);
	if (ret == blkcnt) {
		printf("mmc_bread ok\n");
		if (g_sd_src && !memcmp(g_sd_src,dst,blkcnt*g_mmc_host.read_bl_len)) {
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

CONSOLE_CMD(sd, NULL, sd_entry, CONSOLE_CMD_MODE_SELF, "enter sd test utilities")
CONSOLE_CMD(sd_init,"sd",sd_init,CONSOLE_CMD_MODE_SELF,"sd init")
CONSOLE_CMD(send_cmd,"sd",sd_cmd_send,CONSOLE_CMD_MODE_SELF,"send cmd")
#ifdef SUPPORT_WR
CONSOLE_CMD(sd_write,"sd",sd_write_test,CONSOLE_CMD_MODE_SELF,"sd_write hwpart start blkcnt")
#endif
CONSOLE_CMD(sd_read,"sd",sd_read_test,CONSOLE_CMD_MODE_SELF,"sd_read hwpart start blkcnt")

