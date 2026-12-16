#ifndef FB_HAL_DRIVER_H
#define FB_HAL_DRIVER_H

#include <stdbool.h>
#include <kernel/io.h>
#include <stdio.h>
#include "hc17xx_fb.h"

typedef enum hc_fb_driver_type {
    HC_FB_DRIVER_GCP = 0,
    HC_FB_DRIVER_VCP1 = 1,
    HC_FB_DRIVER_VCP0 = 2,
} hc_fb_driver_type_t;

typedef struct hc_fb_driver {
    int (*hw_init)(struct hcfb_device *fbdev);
    int (*hw_deinit)(struct hcfb_device *fbdev);
    int (*update)(struct hcfb_device *fbdev);
    int (*set_scale)(struct hcfb_device *fbdev);
    int (*show_onoff)(struct hcfb_device *fbdev, bool on);
    int (*set_resolution)(struct hcfb_device *fbdev);
    void *par;
} hc_fb_driver_t;

int hc17xx_fb_gcp_driver_init(hc_fb_driver_t *driver);
int hc17xx_fb_vcp1_driver_init(hc_fb_driver_t *driver);
int hc17xx_fb_vcp0_driver_init(hc_fb_driver_t *driver);
int hcfb_hal_hw_init(struct hcfb_device *fbdev);
int hcfb_hal_hw_deinit(struct hcfb_device *fbdev);
int hcfb_hal_update(struct hcfb_device *fbdev);
int hcfb_hal_set_scale(struct hcfb_device *fbdev);
int hcfb_hal_show_onoff(struct hcfb_device *fbdev, bool onoff);
int hcfb_hal_set_resolution(struct hcfb_device *fbdev);

hc_fb_driver_t *hcfb_hal_driver_create(uint32_t iobase, uint32_t *deoffset, bool *is_transformed);
#endif /* FB_HAL_DRIVER_H */
