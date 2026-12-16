#include <stdlib.h>

#include "fb_hal_driver.h"
#include "hc17xx_fb.h"

int hcfb_hal_hw_init(struct hcfb_device *fbdev)
{
	hc_fb_driver_t *driver = (hc_fb_driver_t *)fbdev->driver;

	return driver->hw_init(fbdev);
}

int hcfb_hal_hw_deinit(struct hcfb_device *fbdev)
{
	hc_fb_driver_t *driver = (hc_fb_driver_t *)fbdev->driver;

	return driver->hw_deinit(fbdev);
}

int hcfb_hal_update(struct hcfb_device *fbdev)
{
	if (fbdev->fb_mem == NULL)
		return 0;

	hc_fb_driver_t *driver = (hc_fb_driver_t *)fbdev->driver;
	return driver->update(fbdev);
}

int hcfb_hal_set_scale(struct hcfb_device *fbdev)
{
	if (fbdev->fb_mem == NULL)
		return 0;

	hc_fb_driver_t *driver = (hc_fb_driver_t *)fbdev->driver;
	return driver->set_scale(fbdev);
}

int hcfb_hal_show_onoff(struct hcfb_device *fbdev, bool onoff)
{
	hc_fb_driver_t *driver = (hc_fb_driver_t *)fbdev->driver;
	return driver->show_onoff(fbdev, onoff);
}

int hcfb_hal_set_resolution(struct hcfb_device *fbdev)
{
	if (fbdev->fb_mem == NULL)
		return 0;

	hc_fb_driver_t *driver = (hc_fb_driver_t *)fbdev->driver;
	return driver->set_resolution(fbdev);
}

hc_fb_driver_t *hcfb_hal_driver_create(uint32_t iobase, uint32_t *deoffset, bool *is_transformed)
{
	hc_fb_driver_t *driver = malloc(sizeof(hc_fb_driver_t));
	if (driver == NULL) {
		return NULL;
	}

	static const struct {
		uint32_t offset_addr;
		int (*init_fn)(hc_fb_driver_t *);
		bool transformed;
	} driver_table[] = {
		{GCP_OFFSET_ADDR, hc17xx_fb_gcp_driver_init, false},
		{VCP1_OFFSET_ADDR, hc17xx_fb_vcp1_driver_init, true},
		{VCP0_OFFSET_ADDR, hc17xx_fb_vcp0_driver_init, true},
	};

	uint32_t match_deoffset = 0;
	bool match_transformed = false;
	bool matched = false;

	for (size_t i = 0; i < sizeof(driver_table) / sizeof(driver_table[0]); i++) {
		if ((iobase & driver_table[i].offset_addr) == driver_table[i].offset_addr) {
			if (driver_table[i].init_fn(driver) != 0) {
				free(driver);
				return NULL;
			}
			match_deoffset = driver_table[i].offset_addr;
			match_transformed = driver_table[i].transformed;
			matched = true;
			break;
		}
	}

	if (!matched) {
		free(driver);
		return NULL;
	}

	if (deoffset)
		*deoffset = match_deoffset;
	if (is_transformed)
		*is_transformed = match_transformed;

	return driver;
}
