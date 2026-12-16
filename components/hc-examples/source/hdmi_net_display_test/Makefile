
cflags-y += -I$(STAGING_DIR)/usr/include/lvgl/

hdmi-net-display-test-y += hdmi_net_display_test.o
ifeq ($(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK),y)
hdmi-net-display-test-y += hdmi_net_display_ui.o
endif
obj-y += hdmi-net-display-test.o
