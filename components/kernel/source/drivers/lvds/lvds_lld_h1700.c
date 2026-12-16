#include "lvds_lld_h1700.h"
#include "lvds_hal.h"
#include "lvds.h"
#include <hcuapi/gpio.h>
#include <kernel/drivers/hc_clk_gate.h>
#define ELOG_OUTPUT_LVL ELOG_LVL_ERROR

typedef struct lvds_reg_base {
	volatile lvds_ctrl_reg_t *reg_cntr;
	volatile lvds_phy_reg_t *reg_phy[2];
} lvds_reg_base_t;

static lvds_reg_base_t lvds_base;

static void lvds_lld_init(void *reg_base, void *sys_base)
{
	lvds_base.reg_cntr = reg_base;
	lvds_base.reg_phy[0] = reg_base + 0x100;
	lvds_base.reg_phy[1] = reg_base + 0x140;
}

//SYS LVDS REG
static void lvds_lld_reset(void)
{
	REG32_SET_BIT(&RST_CTRL1, BIT(8));//lvds_phy_reset
	usleep(1000);
	REG32_CLR_BIT(&RST_CTRL1, BIT(8));
}

static void lvds_lld_open_phy_clk(void)
{
	hc_clk_enable(LVDS_CH1_PIXEL_CLK);
	hc_clk_enable(LVDS_CLK);
	REG32_CLR_BIT(&RST_CTRL1, BIT(8));
	REG32_CLR_BIT(&SYS_CHIPSET_CONTROL_REG0, BIT(25));// open lvds phy
}

static void lvds_lld_open_rgb_clk(void)
{
	hc_clk_enable(RGB_CLK);
}

static void lvds_lld_power_on(unsigned char b_on)
{
	if(b_on)
		REG32_CLR_BIT(&SYS_CHIPSET_CONTROL_REG0, BIT(25));
	else
		REG32_SET_BIT(&SYS_CHIPSET_CONTROL_REG0, BIT(25));
}

static void lvds_lld_phy_ch_enable(uint32_t ch, uint8_t b_enable)
{
	if(ch == 0) {
		REG32_SET_FIELD2(&SYS_CHIPSET_CONTROL_REG0, 23, 1, b_enable);
	} else {
		REG32_SET_FIELD2(&SYS_CHIPSET_CONTROL_REG0, 24, 1, b_enable);
	}
}

static void lvds_lld_wait_pll_lock(void)
{
	uint32_t cnt = 0;

	while(REG32_GET_BIT(&SYS_CHIPSET_READ_OLNY_REG, BIT(8)) == 0) {// lvds_phy_pll_lock
		cnt++;
		if(cnt == 1000) {
			log_e("lvds_lld_wait_pll_lock T O \n");
			break;
		}
		usleep(1000);
	}
}

static void lvds_lld_gpio_set_output_high(unsigned int padctl)
{
	uint32_t bit = BIT(padctl % 32);
	REG32_SET_BIT(&GPIOLVDSCTRL, bit);
}

static void lvds_lld_gpio_set_output_low(unsigned int padctl)
{
	uint32_t bit = BIT(padctl % 32);
	REG32_CLR_BIT(&GPIOLVDSCTRL, bit);
}

static void lvds_lld_set_gpio_output(struct lvds_set_gpio *pad)
{
	if(pad==NULL)
	{
		log_e("error PAD NULL\n");
		return;
	}
	if(pad->padctl>PINPAD_LVDS_RESERVED12)
	{
		log_e("padctl Maximum exceeded\n");
		return;
	}
	gpio_set_output(pad->padctl, pad->value);
	gpio_configure(pad->padctl, GPIO_DIR_OUTPUT);
}

// SYS RGB
static void lvds_lld_ttl_chanel_sel(lvds_channel_sel_e lvds_ttl)
{

}

static void lvds_lld_set_src_sel(lvds_video_src_sel_e src_sel, lvds_video_src_sel_e src1_sel)
{

}

static void lvds_lld_set_rgb_src_video_sel(lvds_rgb_src src_sel_2)
{

}

static void lvds_lld_set_rgb_src_sel2(lvds_rgb_src_show_e r,lvds_rgb_src_show_e g,lvds_rgb_src_show_e b)
{

}

static void lvds_lld_rgb_clk_inv_sel(bool val)
{
	if(val) {
		REG32_SET_BIT(&SYS_CHIPSET_CONTROL_REG, BIT15);
		REG32_SET_BIT(&SYS_CHIPSET_CONTROL_REG, BIT16);
	}
	else {
		REG32_CLR_BIT(&SYS_CHIPSET_CONTROL_REG, BIT15);
		REG32_CLR_BIT(&SYS_CHIPSET_CONTROL_REG, BIT16);
	}
}

// CNTR REG
static void lvds_lld_set_trigger_en(void)
{
	lvds_base.reg_cntr->trig.trigger_en = 1;
}

static uint32_t lvds_lld_get_trigger_en(void)
{
	return lvds_base.reg_cntr->trig.trigger_en;
}

//phy REG
static uint8_t lvds_lld_get_lane_clk_bias_en_reserve(uint32_t ch)
{
	return lvds_base.reg_phy[ch]->reg01.reserve;
}

static void lvds_lld_set_lane_clk_bias_en_reserve(uint32_t ch, unsigned char val)
{
	lvds_base.reg_phy[ch]->reg01.reserve = val;
}

static void lvds_lld_set_driving_capability(uint32_t ch, uint8_t val)
{
	lvds_base.reg_phy[ch]->reg08.driving_capability = val;
}

static uint32_t lvds_lld_get_driving_capability(uint32_t ch)
{
	return lvds_base.reg_phy[ch]->reg08.driving_capability;	
}

static void lvds_lld_set_ttl_driving_capability(uint32_t ch, uint8_t val)
{
	lvds_base.reg_phy[ch]->reg0e.ttl_driving_capability = val;
}

static void lvds_lld_phy_enhance_driving_ability(uint8_t ch, lvds_drive_strength_e strength)
{
	uint8_t val = 0;

	if(strength == LVDS_LLD_PHY_DRIVE_STRENGTH_WEAKEST) {
		val = 00;
	} else if(strength == LVDS_LLD_PHY_DRIVE_STRENGTH_NORMAL) {
		val = 1;
	} else if(strength == LVDS_LLD_PHY_DRIVE_STRENGTH_STRONGEST) {
		val = 0x3;
	} else {
		val = 1;
	}
	lvds_lld_set_driving_capability(ch, val);
}

static void lvds_lld_ttl_enhance_driving_ability(uint8_t ch, lvds_ttl_drive_strength_e strength)
{
	uint8_t val = 0;

	if(strength == LVDS_TTL_DRIVE_STRENGTH_WEAKEST)
		val = 0x88;
	else if(strength == LVDS_TTL_DRIVE_STRENGTH_NORMAL)
		val = 0xcc;
	else if(strength == LVDS_TTL_DRIVE_STRENGTH_ENHANCE)
		val = 0xee;
	else if(strength == LVDS_TTL_DRIVE_STRENGTH_STRONGEST)
		val = 0xff;
	else
		val = 0xcc;

	lvds_lld_set_ttl_driving_capability(ch, val);
}

static bool lvds_lld_is_working(void)
{
	return lvds_lld_get_lane_clk_bias_en_reserve(1);
}

static void lvds_lld_enable_work(void)
{
	lvds_lld_set_lane_clk_bias_en_reserve(1, 0x2);
}

static void lvds_lld_set_cfg(lvds_configure_t *lvds_cfg, uint8_t ch)
{
	lvds_ctrl_reg_t *reg_ctrl = lvds_base.reg_cntr;
	reg_ctrl->cfg.channel_mode = lvds_cfg->channel_mode;
	reg_ctrl->cfg.map_mode = lvds_cfg->map_mode;

	if(ch) {
		reg_ctrl->cfg.ch1_invert_clk_sel = lvds_cfg->ch1_invert_clk_sel;
		reg_ctrl->cfg.ch1_clk_gate = lvds_cfg->ch1_clk_gate;
	} else {
		reg_ctrl->cfg.ch0_invert_clk_sel = lvds_cfg->ch0_invert_clk_sel;
		reg_ctrl->cfg.ch0_clk_gate = lvds_cfg->ch0_clk_gate;
	}
	reg_ctrl->cfg.hsync_polarity = lvds_cfg->hsync_polarity;
	reg_ctrl->cfg.vsync_polarity = lvds_cfg->vsync_polarity;
	reg_ctrl->cfg.chx_swap_ctrl = lvds_cfg->chx_swap_ctrl;
	reg_ctrl->cfg.de_polarity = lvds_cfg->de_polarity;
	reg_ctrl->cfg.sync_mode = lvds_cfg->sync_mode;
	reg_ctrl->cfg.sync_auto = lvds_cfg->sync_auto;
	reg_ctrl->cfg.sync_disable = lvds_cfg->sync_disable;
	reg_ctrl->cfg.lvds_en = 1;
}

static lvds_configure_t lvds_lld_get_cfg(void)
{
	lvds_configure_t lvds_cfg = {0};
	lvds_ctrl_reg_t *reg_ctrl = lvds_base.reg_cntr;
	lvds_cfg.channel_mode = reg_ctrl->cfg.channel_mode;
	lvds_cfg.map_mode = reg_ctrl->cfg.map_mode;
	lvds_cfg.ch0_invert_clk_sel = reg_ctrl->cfg.ch0_invert_clk_sel;
	lvds_cfg.ch1_invert_clk_sel = reg_ctrl->cfg.ch1_invert_clk_sel;
	lvds_cfg.hsync_polarity = reg_ctrl->cfg.hsync_polarity;
	lvds_cfg.vsync_polarity = reg_ctrl->cfg.vsync_polarity;
	lvds_cfg.de_polarity = reg_ctrl->cfg.de_polarity;
	lvds_cfg.sync_mode = reg_ctrl->cfg.sync_mode;
	lvds_cfg.sync_auto = reg_ctrl->cfg.sync_auto;
	lvds_cfg.sync_disable = reg_ctrl->cfg.sync_disable;
	lvds_cfg.chx_swap_ctrl = reg_ctrl->cfg.chx_swap_ctrl;
	lvds_cfg.ch1_clk_gate = reg_ctrl->cfg.ch1_clk_gate;
	lvds_cfg.ch0_clk_gate = reg_ctrl->cfg.ch0_clk_gate;
	return lvds_cfg;
}

static void lvds_lld_phy_mode_init(uint8_t ch, uint8_t mode, uint8_t lvds_reset)
{
	static char status_frist = 1;
	lvds_phy_reg_t *reg_phy[2] = {lvds_base.reg_phy[0], lvds_base.reg_phy[1]};
	if(lvds_reset)
		status_frist = 1;

	if(status_frist)
		lvds_lld_power_on(0);

	if(mode) {
		lvds_lld_phy_ch_enable(0, 0);
		lvds_lld_phy_ch_enable(1, 0);
		usleep(10000);
		if(status_frist)
			lvds_lld_power_on(1);
		lvds_lld_phy_ch_enable(0, 1);
		lvds_lld_phy_ch_enable(1, 1);
		reg_phy[0]->reg21.digital_internal_en = 0;
		reg_phy[1]->reg21.digital_internal_en = 0;
		reg_phy[0]->reg0c.reserve_1 = 1;
		reg_phy[1]->reg0c.reserve_1 = 1;
		reg_phy[0]->reg0c.pll_en = 0;//enable
		reg_phy[1]->reg0c.pll_en = 0;//enable
		lvds_lld_wait_pll_lock();
		reg_phy[0]->reg21.digital_internal_en = 1;
		reg_phy[1]->reg21.digital_internal_en = 1;
		lvds_lld_set_trigger_en();
	} else {
		lvds_lld_phy_ch_enable(ch, 0);
		usleep(10000);
		if(status_frist)
			lvds_lld_power_on(1);
		lvds_lld_phy_ch_enable(ch, 1);
		reg_phy[ch]->reg21.digital_internal_en = 0;
		reg_phy[ch]->reg0c.reserve_1 = 1;
		reg_phy[ch]->reg0c.pll_en = 0;//enable
		if (status_frist && ch == 1) {
			reg_phy[0]->reg00.lvds_mode_en = 1;
			reg_phy[0]->reg0c.pll_en = 0;//enable
			reg_phy[0]->reg21.digital_internal_en = 1;
		}
		lvds_lld_wait_pll_lock();
		reg_phy[ch]->reg21.digital_internal_en = 1;
		lvds_lld_set_trigger_en();
		if (status_frist && ch == 1) {
			lvds_lld_phy_ch_enable(ch, 0);
			usleep(10000);
			lvds_lld_phy_ch_enable(ch, 1);
		}
	}
	status_frist=0;
}

static void lvds_lld_phy_ttl_mode_init(uint8_t ch)
{
	lvds_phy_reg_t *reg_phy[2] = {lvds_base.reg_phy[0], lvds_base.reg_phy[1]};
	reg_phy[ch]->reg02.lane_clk_lvds_mode_en = 0;
	//disable lvds mode
	reg_phy[ch]->reg00.lvds_mode_en = 0;
	//enable ttl mode
	reg_phy[ch]->reg00.ttl_mode_en = 1;
	//disable lane clk bias en
	reg_phy[ch]->reg01.lane_clk_bias_en = 0;

	reg_phy[ch]->reg00.lane_clk_en = 0x3f;
	//enable lane clk ttl mode
	reg_phy[ch]->reg04.lane_clk_ttl_mode_en = 0x3f;
	//enable lane clk ttl data trans
	reg_phy[ch]->reg05.lane_clk_ttl_data_trans_en = 0x3f;
}

int hc17xx_lvds_driver_init(hc_lvds_driver_t *driver)
{
	driver->init = lvds_lld_init;
	driver->reset = lvds_lld_reset;
	driver->phy_enhance_driving_ability = lvds_lld_phy_enhance_driving_ability;
	driver->ttl_enhance_driving_ability = lvds_lld_ttl_enhance_driving_ability;
	driver->set_trigger_en = lvds_lld_set_trigger_en;
	driver->set_cfg = lvds_lld_set_cfg;
	driver->phy_mode_init = lvds_lld_phy_mode_init;
	driver->phy_ttl_mode_init = lvds_lld_phy_ttl_mode_init;
	driver->set_gpio_output = lvds_lld_set_gpio_output;
	driver->get_cfg = lvds_lld_get_cfg;
	driver->set_src_sel = lvds_lld_set_src_sel;
	driver->is_working = lvds_lld_is_working;
	driver->enable_work = lvds_lld_enable_work;
	driver->rgb_clk_inv_sel = lvds_lld_rgb_clk_inv_sel;
	driver->set_rgb_src_video_sel = lvds_lld_set_rgb_src_video_sel;
	driver->set_rgb_src_sel2 = lvds_lld_set_rgb_src_sel2;
	driver->ttl_chanel_sel = lvds_lld_ttl_chanel_sel;
	driver->open_phy_clk = lvds_lld_open_phy_clk;
	driver->open_rgb_clk = lvds_lld_open_rgb_clk;
	return 0;
}
