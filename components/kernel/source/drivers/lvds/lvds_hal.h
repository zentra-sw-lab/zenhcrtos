#ifndef _LVDS_HAL_H_
#define _LVDS_HAL_H_
#include "lvds.h"

typedef enum _LVDS_VIDEO_SOURCE_CTRL_SRC_{
	LVDS_VIDEO_SRC_CTRL_SEL_FXDE,
	LVDS_VIDEO_SRC_CTRL_SEL_4KDE,
	LVDS_VIDEO_SRC_CTRL_SEL_HDMI_RX,
	LVDS_VIDEO_SRC_CTRL_SEL_PQ,
}LVDS_VIDEO_SOURCE_CTRL_SRC;

typedef enum _E_LVDS_CHANNEL_MODE_ {
	E_CHANNEL_MODE_SINGLE_IN_SINGLE_OUT,
	E_CHANNEL_MODE_SINGLE_IN_DUAL_OUT,
} E_LVDS_CHANNEL_MODE;

typedef enum _E_LVDS_MAP_MODE_ {
	E_MAP_MODE_VESA_24BIT,
	E_MAP_MODE_VESA_18BIT_OR_JEDIA,
} E_LVDS_MAP_MODE;

typedef enum _E_LVDS_EVEN_ODD_ADJUST_MODE_ {
	E_ADJUST_MODE_FRAME_START,
	E_ADJUST_MODE_HSYNC_POS,
	E_ADJUST_MODE_VSYNC_POS,
} E_LVDS_EVEN_ODD_ADJUST_MODE;

typedef struct hc_lvds_driver {
    void (*init)(void *reg_base, void *sys_base);
    void (*reset)(void);
	void (*set_trigger_en)(void);
	void (*phy_enhance_driving_ability)(uint8_t ch, lvds_drive_strength_e strength);
	void (*ttl_enhance_driving_ability)(uint8_t ch, lvds_ttl_drive_strength_e strength);
	void (*set_cfg)(lvds_configure_t *lvds_cfg,uint8_t ch);
	lvds_configure_t (*get_cfg)(void);
    void (*phy_mode_init)(uint8_t ch, uint8_t mode, uint8_t lvds_reset);
    void (*phy_ttl_mode_init)(uint8_t ch);
	void (*set_gpio_output)(struct lvds_set_gpio *pad);
	void (*set_src_sel)(lvds_video_src_sel_e src_sel, lvds_video_src_sel_e src1_sel);
    bool (*is_working)(void);
    void (*enable_work)(void);
    void (*rgb_clk_inv_sel)(bool inv_sel);
    void (*set_rgb_src_video_sel)(lvds_rgb_src src_sel);
    void (*set_rgb_src_sel2)(lvds_rgb_src_show_e src_sel0, lvds_rgb_src_show_e src_sel1, lvds_rgb_src_show_e src_sel2);
    void (*ttl_chanel_sel)(lvds_channel_sel_e ch);
    void (*open_phy_clk)(void);
	void (*open_rgb_clk)(void);
} hc_lvds_driver_t;

void lvds_hal_get_base_addr(void **reg_base, void **sys_base);
void lvds_hal_init(void *reg_base, void *sys_base);
void lvds_hal_phy_mode_init(uint8_t ch, uint8_t mode, uint8_t lvds_reset);
void lvds_hal_phy_ttl_mode_init(uint8_t ch);
void lvds_hal_phy_enhance_driving_ability(uint8_t ch, lvds_drive_strength_e strength);
void lvds_hal_ttl_enhance_driving_ability(uint8_t ch, lvds_drive_strength_e strength);
void lvds_hal_reset(void);
void lvds_hal_set_gpio_output(struct lvds_set_gpio *pad);
void lvds_hal_set_trigger_en(void);
void lvds_hal_set_cfg(lvds_configure_t *lvds_cfg, uint8_t ch);
lvds_configure_t lvds_hal_get_cfg(void);
void lvds_hal_set_src_sel(lvds_video_src_sel_e src_sel, lvds_video_src_sel_e src1_sel);
bool lvds_hal_is_working(void);
void lvds_hal_enable_work(void);
void lvds_hal_rgb_clk_inv_sel(bool inv_sel);
void lvds_hal_set_rgb_src_video_sel(lvds_rgb_src src_sel);
void lvds_hal_set_rgb_src_sel2(lvds_rgb_src src_sel0, lvds_rgb_src src_sel1, lvds_rgb_src src_sel2);
void lvds_hal_ttl_chanel_sel(lvds_channel_sel_e ch);
void lvds_hal_open_phy_clk(void);
void lvds_hal_open_rgb_clk(void);

#if CONFIG_SOC_HC16XX
int hc16xx_lvds_driver_init(hc_lvds_driver_t *driver);
hc_lvds_driver_t *hc_lvds_hal_16xx_driver_create(void);
#endif
#if CONFIG_SOC_HC17XX
int hc17xx_lvds_driver_init(hc_lvds_driver_t *driver);
hc_lvds_driver_t *hc_lvds_hal_17xx_driver_create(void);
#endif
#endif


