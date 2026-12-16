_standby-y += standby_common.o
_standby-$(CONFIG_DRV_STANDBY) += standby.o standby_dev.o standby_cache.o

ifeq ($(CONFIG_DRV_STANDBY),y)
_standby-$(CONFIG_SOC_HC15XX) += standby_hc15xx.o
_standby-$(CONFIG_SOC_HC16XX) += standby_hc16xx.o
_standby-$(CONFIG_SOC_HC17XX) += standby_hc17xx.o
endif

obj-y += _standby.o
