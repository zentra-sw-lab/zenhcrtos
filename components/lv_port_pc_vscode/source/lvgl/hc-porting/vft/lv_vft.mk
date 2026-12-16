CSRCS += lv_vft.c
CSRCS += lv_vft_font_loader.c
CSRCS += vft_refr_timer_ops.c

DEPPATH += --dep-path $(LVGL_DIR)/$(LVGL_DIR_NAME)/hc-porting/vft
VPATH += :$(LVGL_DIR)/$(LVGL_DIR_NAME)/hc-porting/vft

CFLAGS += "-I$(LVGL_DIR)/$(LVGL_DIR_NAME)/hc-porting/vft"
