#include "lvds_hal.h"

static hc_lvds_driver_t *lvds_driver = NULL;

void lvds_hal_get_base_addr(void **reg_base, void **sys_base)
{
	*reg_base = (void *)&LVDS;
	*sys_base = (void *)&MSYSIO0;
}

void lvds_hal_init(void *reg_base, void *sys_base)
{
	lvds_driver->init(reg_base, sys_base);
}

void lvds_hal_phy_mode_init(uint8_t ch,uint8_t mode, uint8_t lvds_reset)
{
	lvds_driver->phy_mode_init(ch, mode, lvds_reset);
}

void lvds_hal_phy_ttl_mode_init(uint8_t ch)
{
	lvds_driver->phy_ttl_mode_init(ch);
}

void lvds_hal_phy_enhance_driving_ability(uint8_t ch, lvds_drive_strength_e strength)
{
	lvds_driver->phy_enhance_driving_ability(ch, strength);
}

void lvds_hal_ttl_enhance_driving_ability(uint8_t ch, lvds_drive_strength_e strength)
{
	lvds_driver->ttl_enhance_driving_ability(ch, strength);
}

void lvds_hal_reset(void)
{
	lvds_driver->reset();
}

void lvds_hal_set_gpio_output(struct lvds_set_gpio *pad)
{
	lvds_driver->set_gpio_output(pad);
}

void lvds_hal_set_trigger_en(void)
{
	lvds_driver->set_trigger_en();
}

void lvds_hal_set_cfg(lvds_configure_t *lvds_cfg, uint8_t ch)
{
	lvds_driver->set_cfg(lvds_cfg, ch);
}

lvds_configure_t lvds_hal_get_cfg(void)
{
	return lvds_driver->get_cfg();
}

void lvds_hal_set_src_sel(lvds_video_src_sel_e src_sel, lvds_video_src_sel_e src1_sel)
{
	lvds_driver->set_src_sel(src_sel, src1_sel);
}

bool lvds_hal_is_working(void)
{
	return lvds_driver->is_working();
}

void lvds_hal_enable_work(void)
{
	lvds_driver->enable_work();
}

void lvds_hal_rgb_clk_inv_sel(bool inv_sel)
{
	lvds_driver->rgb_clk_inv_sel(inv_sel);
}

void lvds_hal_set_rgb_src_video_sel(lvds_rgb_src src_sel)
{
	lvds_driver->set_rgb_src_video_sel(src_sel);
}

void lvds_hal_set_rgb_src_sel2(lvds_rgb_src src_sel0, lvds_rgb_src src_sel1, lvds_rgb_src src_sel2)
{
	lvds_driver->set_rgb_src_sel2(src_sel0, src_sel1, src_sel2);
}

void lvds_hal_ttl_chanel_sel(lvds_channel_sel_e ch)
{
	lvds_driver->ttl_chanel_sel(ch);
}

void lvds_hal_open_phy_clk(void)
{
	lvds_driver->open_phy_clk();
}

void lvds_hal_open_rgb_clk(void)
{
	lvds_driver->open_rgb_clk();
}

#if CONFIG_SOC_HC16XX
hc_lvds_driver_t *hc_lvds_hal_16xx_driver_create(void)
{
	hc_lvds_driver_t *driver = (hc_lvds_driver_t *)malloc(sizeof(hc_lvds_driver_t));
	if (!driver) {
		log_e("Failed to allocate memory for LVDS driver");
		return NULL;
	}

	memset(driver, 0, sizeof(hc_lvds_driver_t));

	if (hc16xx_lvds_driver_init(driver) != 0) {
		free(driver);
		return NULL;
	}

	lvds_driver = driver;
	return driver;
}
#endif
#if CONFIG_SOC_HC17XX
hc_lvds_driver_t *hc_lvds_hal_17xx_driver_create(void)
{
	hc_lvds_driver_t *driver = (hc_lvds_driver_t *)malloc(sizeof(hc_lvds_driver_t));
	if (!driver) {
		log_e("Failed to allocate memory for LVDS driver");
		return NULL;
	}

	memset(driver, 0, sizeof(hc_lvds_driver_t));

	if (hc17xx_lvds_driver_init(driver) != 0) {
		free(driver);
		return NULL;
	}

	lvds_driver = driver;
	return driver;
}
#endif
