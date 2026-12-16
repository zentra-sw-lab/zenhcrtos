#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/delay.h>
#include <kernel/lib/console.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <kernel/lib/console.h>
#include <linux/sched.h>
#include "bouncebuf.h"

#include <hcuapi/iocbase.h>
#include "dw_mmc_boot.h"

static int dwmci_wait_reset(struct dwmci_host *host, u32 value)
{
	unsigned long timeout = 1000;
	u32 ctrl;

	dwmci_writel(host, DWMCI_CTRL, value);

	while (timeout--) {
		ctrl = dwmci_readl(host, DWMCI_CTRL);
		if (!(ctrl & DWMCI_RESET_ALL))
			return 1;
	}
	return 0;
}

static void dwmci_wait_while_busy(struct dwmci_host *host, struct mmc_cmd *cmd)
{
	unsigned int timeout = 250; /* 2msec */
	ulong start;

	while (dwmci_readl(host, DWMCI_STATUS) & DWMCI_BUSY) {
		usleep(2000);
		timeout--;
		if (timeout == 0) {
			printf("%s: Timeout on data busy, continue anyway\n",
			      __func__);
		}
	}
}

static int dwmci_set_transfer_mode(struct dwmci_host *host,
				  struct mmc_data *data)
{
   unsigned long mode;

   mode = DWMCI_CMD_DATA_EXP;
   if (data->flags & MMC_DATA_WRITE)
	   mode |= DWMCI_CMD_RW;

   return mode;
}

static int dwmci_fifo_ready(struct dwmci_host *host, u32 bit, u32 *len)
{
  u32 timeout = 20000;

  *len = dwmci_readl(host, DWMCI_STATUS);
  while (--timeout && (*len & bit)) {
	  udelay(200);
	  *len = dwmci_readl(host, DWMCI_STATUS);
  }

  if (!timeout) {
	  printf("%s: FIFO underflow timeout\n", __func__);
	  return -ETIMEDOUT;
  }

  return 0;
}

static int dwmci_data_transfer(struct dwmci_host *host, struct mmc_data *data)
{
  int ret = 0;
  u32 timeout, mask, size, i, len = 0;
  u32 *buf = NULL;
  u32 time_cnt = 0;
  size = data->blocksize * data->blocks;
  if (data->flags == MMC_DATA_READ)
	  buf = (unsigned int *)data->dest;
  else
	  buf = (unsigned int *)data->src;

  time_cnt = H16XX_DATA_TIMEOUT_CNT;
  size /= 4;

  for (;;) {
	  mask = dwmci_readl(host, DWMCI_RINTSTS);
	  /* Error during data transfer */
	  if (mask & (DWMCI_DATA_ERR | DWMCI_DATA_TOUT)) {
		  printf("%s: DATA ERROR! mask=0x%x\n", __func__,mask);
		  ret = -EINVAL;
		  break;
	  }

	  if (size) {
		  len = 0;
		  if (data->flags == MMC_DATA_READ &&
			  (mask & (DWMCI_INTMSK_RXDR | DWMCI_INTMSK_DTO))) {
			  dwmci_writel(host, DWMCI_RINTSTS,
					   mask & (DWMCI_INTMSK_RXDR |
						   DWMCI_INTMSK_DTO));
			  while (size) {
				  ret = dwmci_fifo_ready(host,
						  DWMCI_FIFO_EMPTY,
						  &len);
				  if (ret < 0)
					  break;
	  
				  len = (len >> DWMCI_FIFO_SHIFT) &
						  DWMCI_FIFO_MASK;
				  len = min(size, len);
				  for (i = 0; i < len; i++)
					  *buf++ =
					  dwmci_readl(host, DWMCI_DATA);
				  size = size > len ? (size - len) : 0;
			  }
		  } else if (data->flags == MMC_DATA_WRITE &&
				 (mask & DWMCI_INTMSK_TXDR)) {
			  while (size) {
				  ret = dwmci_fifo_ready(host,
						  DWMCI_FIFO_FULL,
						  &len);
				  if (ret < 0)
					  break;
	  
				  len = host->fifo_depth - ((len >>
						 DWMCI_FIFO_SHIFT) &
						 DWMCI_FIFO_MASK);
				  len = min(size, len);
				  for (i = 0; i < len; i++)
					  dwmci_writel(host, DWMCI_DATA,
							   *buf++);
				  size = size > len ? (size - len) : 0;
			  }
			  dwmci_writel(host, DWMCI_RINTSTS,
					   DWMCI_INTMSK_TXDR);
		  }
	  }
	  
	  /* Data arrived correctly */
	  if (mask & DWMCI_INTMSK_DTO) {
		  ret = 0;
		  break;
	  }

	  /* Check for timeout */
	  usleep(2000);
	  time_cnt--;
	  if (time_cnt == 0) {
	      printf("%s: Timeout waiting for data!\n", __func__);
		  ret = -ETIMEDOUT;
		  break;
	  }
  }

  dwmci_writel(host, DWMCI_RINTSTS, mask);

  return ret;
}

static int dwmci_send_cmd_common(struct dwmci_host *host, struct mmc_cmd *cmd,
				 struct mmc_data *data, void *cur_idmac)
{
	int ret = 0, flags = 0, i;
	u32 retry = 100000;
	u32 mask;
	struct bounce_buffer bbstate;

	dwmci_wait_while_busy(host, cmd);
	dwmci_writel(host, DWMCI_RINTSTS, DWMCI_INTMSK_ALL);

	if (data) {
		if (1) {
			dwmci_writel(host, DWMCI_BLKSIZ, data->blocksize);
			dwmci_writel(host, DWMCI_BYTCNT,
				     data->blocksize * data->blocks);
			dwmci_wait_reset(host, DWMCI_CTRL_FIFO_RESET);
		}
	}

	dwmci_writel(host, DWMCI_CMDARG, cmd->cmdarg);

	if (data)
		flags = dwmci_set_transfer_mode(host, data);

	if ((cmd->resp_type & MMC_RSP_136) && (cmd->resp_type & MMC_RSP_BUSY))
		return -EBUSY;

	if (cmd->cmdidx == MMC_CMD_STOP_TRANSMISSION)
		flags |= DWMCI_CMD_ABORT_STOP;
	else
		flags |= DWMCI_CMD_PRV_DAT_WAIT;

	if (cmd->resp_type & MMC_RSP_PRESENT) {
		flags |= DWMCI_CMD_RESP_EXP;
		if (cmd->resp_type & MMC_RSP_136)
			flags |= DWMCI_CMD_RESP_LENGTH;
	}

	if (cmd->resp_type & MMC_RSP_CRC)
		flags |= DWMCI_CMD_CHECK_CRC;

	flags |= cmd->cmdidx | DWMCI_CMD_START | DWMCI_CMD_USE_HOLD_REG;

	printf("Sending CMD%d\n", cmd->cmdidx);

	dwmci_writel(host, DWMCI_CMD, flags);

	for (i = 0; i < retry; i++) {
		mask = dwmci_readl(host, DWMCI_RINTSTS);
		if (mask & DWMCI_INTMSK_CDONE) {
			if (!data)
				dwmci_writel(host, DWMCI_RINTSTS, mask);
			break;
		}
	}

	if (i == retry) {
		printf("%s: Timeout\n", __func__);
		return -ETIMEDOUT;
	}

	if (mask & DWMCI_INTMSK_RTO) {
		/*
		 * Timeout here is not necessarily fatal. (e)MMC cards
		 * will splat here when they receive CMD55 as they do
		 * not support this command and that is exactly the way
		 * to tell them apart from SD cards. Thus, this output
		 * below shall be printf(). eMMC cards also do not favor
		 * CMD8, please keep that in mind.
		 */
		printf("%s: Response Timeout\n", __func__);
		return -ETIMEDOUT;
	} else if (mask & DWMCI_INTMSK_RE) {
		printf("%s: Response Error\n", __func__);
		return -EIO;
	} else if ((cmd->resp_type & MMC_RSP_CRC) &&
		   (mask & DWMCI_INTMSK_RCRC)) {
		printf("%s: Response CRC Error\n", __func__);
		return -EIO;
	}

	if (cmd->resp_type & MMC_RSP_PRESENT) {
		if (cmd->resp_type & MMC_RSP_136) {
			cmd->response[0] = dwmci_readl(host, DWMCI_RESP3);
			cmd->response[1] = dwmci_readl(host, DWMCI_RESP2);
			cmd->response[2] = dwmci_readl(host, DWMCI_RESP1);
			cmd->response[3] = dwmci_readl(host, DWMCI_RESP0);
		} else {
			cmd->response[0] = dwmci_readl(host, DWMCI_RESP0);
		}
	}

	if (data) {
		ret = dwmci_data_transfer(host, data);
	}

	udelay(100);

	return ret;
}
				 
int dwmci_send_cmd(struct dwmci_host *host, struct mmc_cmd *cmd,
			  struct mmc_data *data)
{
	const unsigned int buf_size = data ? DIV_ROUND_UP(data->blocks, 8) : 0;
	
	return dwmci_send_cmd_common(host, cmd, data, NULL);
}

static int dwmci_control_clken(struct dwmci_host *host, bool on)
{
	const u32 val = on ? DWMCI_CLKEN_ENABLE | DWMCI_CLKEN_LOW_PWR : 0;
	const u32 cmd_only_clk = DWMCI_CMD_PRV_DAT_WAIT | DWMCI_CMD_UPD_CLK;
	int timeout = 10000;
	u32 status;

	dwmci_writel(host, DWMCI_CLKENA, val);

	/* Inform CIU */
	dwmci_writel(host, DWMCI_CMD, DWMCI_CMD_START | cmd_only_clk);
	do {
		status = dwmci_readl(host, DWMCI_CMD);
		if (timeout-- < 0) {
			printf("%s: Timeout!\n", __func__);
			return -ETIMEDOUT;
		}
	} while (status & DWMCI_CMD_START);

	return 0;
}

/*
 * Update the clock divider.
 *
 * To prevent a clock glitch keep the clock stopped during the update of
 * clock divider and clock source.
 */
static int dwmci_update_div(struct dwmci_host *host, u32 div)
{
	int ret;

	/* Disable clock */
	ret = dwmci_control_clken(host, false);
	if (ret)
		return ret;

	/* Set clock to desired speed */
	dwmci_writel(host, DWMCI_CLKDIV, div);
	dwmci_writel(host, DWMCI_CLKSRC, 0);

	/* Enable clock */
	return dwmci_control_clken(host, true);
}

static int dwmci_setup_bus(struct dwmci_host *host, u32 freq)
{
	u32 div;
	unsigned long sclk;
	int ret;

	if (freq == host->cur_clock || freq == 0)
		return 0;

	/*
	 * If host->get_mmc_clk isn't defined, then assume that host->bus_hz is
	 * source clock value. host->bus_hz should be set by user.
	 */
	sclk = MMC_HOST_SRC_CLK;
	if (sclk == freq)
		div = 0; /* bypass mode */
	else
		div = DIV_ROUND_UP(sclk, 2 * freq);
	printf("[%s][%d]freq=%d,div=%d\n",__FUNCTION__,__LINE__,freq,div);
	ret = dwmci_update_div(host, div);
	if (ret)
		return ret;

	host->cur_clock = freq;

	return 0;
}

static void dwmci_init_fifo(struct dwmci_host *host)
{
	u32 fifo_thr, fifoth_val;

	if (!host->fifo_depth) {
		u32 fifo_size;

		/*
		 * Automatically detect FIFO depth from FIFOTH register.
		 * Power-on value of RX_WMark is FIFO_DEPTH-1.
		 */
		fifo_size = dwmci_readl(host, DWMCI_FIFOTH);
		fifo_size = ((fifo_size & RX_WMARK_MASK) >> RX_WMARK_SHIFT) + 1;
		host->fifo_depth = fifo_size;
	}

	fifo_thr = host->fifo_depth / 2;
	fifoth_val = MSIZE(0x2) | RX_WMARK(fifo_thr - 1) | TX_WMARK(fifo_thr);
	dwmci_writel(host, DWMCI_FIFOTH, fifoth_val);
}

//only support 3.3v
static int dw_mci_hc1600_switch_voltage(struct dwmci_host *mmc)
{
	u32 tmp_val, uhs = 0;
	u32 *reg;
	reg = H16XX_MMC_LDO_CTL_REG_ADDR;
	tmp_val = readl(reg);
	tmp_val &= ~(0x3 << 24);
	tmp_val |= (0x1 << 24); // bit[25:24] = 0x1
	writel(tmp_val, reg);
	//printf("set voltage - %s V\n", mmc->signal_voltage == MMC_SIGNAL_VOLTAGE_180 ? "1.8" : "3.3");
	msleep(10);
}

int dwmci_set_ios(struct dwmci_host *host)
{
	u32 ctype, regs;
	
	dwmci_setup_bus(host, host->clock);
	#ifndef BUS_WIDTH_FORCE_1BIT
	printf("Bus width = %d, clock: %d\n",  host->bus_width, host->clock);
	switch (host->bus_width) {
	case 8:
		ctype = DWMCI_CTYPE_8BIT;
		break;
	case 4:
		ctype = DWMCI_CTYPE_4BIT;
		break;
	default:
		ctype = DWMCI_CTYPE_1BIT;
		break;
	}
	#else
	printf("Bus width = %d, clock: %d\n",  1, host->clock);
	ctype = DWMCI_CTYPE_1BIT;
	#endif
	dwmci_writel(host, DWMCI_CTYPE, ctype);

	regs = dwmci_readl(host, DWMCI_UHS_REG);
	regs &= ~DWMCI_DDR_MODE;

	dwmci_writel(host, DWMCI_UHS_REG, regs);
	
	dw_mci_hc1600_switch_voltage(host);
	return 0;
}

void h16xx_mmc_clk_disable(u8 enable)
{
	u32 *reg;
	u32 tmp_val;
	reg = H16XX_MMC_GATE_EN_ADDR;
	tmp_val = readl(reg);
	if (enable == 1) {
		tmp_val &= ~(1 << 1);
	} else {
		tmp_val |= (1 << 1);
	}
	writel(tmp_val, reg);
}

int h16xx_board_int(struct dwmci_host *host)
{
	u32 *reg;
	u32 tmp_val;
	u32 voltage_sel;

	#define CONFIG_H1600_SDIO_SRC_CLK_198MHZ (0x3 << 20)
	voltage_sel = CONFIG_H1600_SDIO_SRC_CLK_198MHZ;
	reg = H16XX_MMC_SRC_CLK_SEL_ADDR;
	tmp_val = readl(reg);
	tmp_val &= ~(0x3 << 20);
	tmp_val |= voltage_sel;
	tmp_val |= (0x1 << 1);
	writel(tmp_val, reg);

	printf("setup source clock"
		 " : 0x%x (0x0:49MHZ 0x1:99Mhz 0x2:150Mhz 0x3:198Mhz)\n",
		 (voltage_sel >> 20));

	/* setup voltage as 3.3 */
	reg = H16XX_MMC_LDO_CTL_REG_ADDR;
	tmp_val = readl(reg);
	tmp_val &= ~(0x3 << 24);
	tmp_val |= (0x1 << 24); // bit[25:24] = 0x1

	writel(tmp_val, reg);
	
	reg = H16XX_MMC_T0_T3_PINMUX_ADDR;
	tmp_val = 0xf9f9f9f9;
	writel(tmp_val, reg);
	reg = H16XX_MMC_T4_T7_PINMUX_ADDR;
	tmp_val = readl(reg);
	tmp_val &= ~(0xff | 0xff << 8 | 0xff << 16);
	tmp_val |= 0xf9f9f9;
	writel(tmp_val, reg);
	h16xx_mmc_clk_disable(1);
	printf("[%s][%d]\n",__FUNCTION__,__LINE__);
}

int dwmci_init(struct dwmci_host *host) 
{
	h16xx_board_int(host);

	dwmci_writel(host, DWMCI_PWREN, 1);

	if (!dwmci_wait_reset(host, DWMCI_RESET_ALL)) {
		printf("%s[%d] Fail-reset!!\n", __func__, __LINE__);
		return -EIO;
	}

	/* Enumerate at 400KHz */
	dwmci_setup_bus(host, MMC_CFG_FRE_MIN);

	dwmci_writel(host, DWMCI_RINTSTS, 0xffffffff);
	dwmci_writel(host, DWMCI_INTMASK, 0);

	dwmci_writel(host, DWMCI_TMOUT, 0xffffffff);

	dwmci_writel(host, DWMCI_BMOD, 1);
	dwmci_init_fifo(host);

	dwmci_writel(host, DWMCI_CLKENA, 0);
	dwmci_writel(host, DWMCI_CLKSRC, 0);
	return 0;
}

