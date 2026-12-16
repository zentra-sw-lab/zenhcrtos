cflags-y += -Wno-error=format= -Wno-error=int-conversion -Wno-error=sign-compare
cflags-y += -DGE_VERIFY
cflags-y += -I$(STAGING_DIR)/usr/include/lvgl
cflags-y += -I$(STAGING_DIR)/usr/include/lvgl/lvgl
cflags-y += -I$(STAGING_DIR)/usr/include/lvgl/lvgl/src
__ge-y += hcge_blit_test2.o hcge_display_rgb.o hcge_rotate_test.o hcge_cust_api_test.o customer_api/mi_gfx.o
__ge-y += hcge_fill_rect_test.o
__ge-$(CONFIG_CMDS_GE_ALPHA_BLEND_TEST) += hcge_alpha_blend_test.o
__ge-$(CONFIG_CMDS_GE_CAPABILITY_TEST) += hcge_driver_capability_test.o
__ge-$(CONFIG_CMDS_GE_LVGL_G2D_BLIT_TEST) += hcge_lvgl_g2d_blit_test.o
__ge-y += hcge_blit_direct_test.o
__ge-y += hcge_stretch_blit_test.o
obj-y += __ge.o
