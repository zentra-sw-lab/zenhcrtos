cflags-y += -Wno-format-nonliteral
lcd_test-y +=timing_set.o color.o lcd_test.o
lcd_test-$(CONFIG_DRV_LCD_SHOW) += lcd_gui_show.o lcd_gui.o
lcd_test-$(CONFIG_DRV_RGB) += rgb_test.o
lcd_test-$(CONFIG_DRV_LVDS) += lvds_test.o
lcd_test-$(CONFIG_DRV_MIPI) += mipi_test.o
obj-y += lcd_test.o
