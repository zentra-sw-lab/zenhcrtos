cflags-y += -Wno-sign-compare
cflags-y += -Dmmc_set_blocklen=clark_mmc_set_blocklen
cflags-y += -Dmmc_set_clock=clark_mmc_set_clock

ifeq ($(CONFIG_CMDS_SD_CONFIG),y)
sd-$(CONFIG_CMDS_SD_CONFIG) += sd_config.o
else
sd-$(CONFIG_CMDS_SD) += h16_sd.o dw_mmc.o bouncebuf.o my_code.o
#sd-$(CONFIG_CMDS_SD) += h16_sd_boot_wr.o dw_mmc_boot.o
#sd-$(CONFIG_CMDS_SD) += h16_sd_boot.o dw_mmc_boot.o
endif

obj-y += sd.o
