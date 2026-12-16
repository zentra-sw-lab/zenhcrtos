cflags-y += -Wno-error=format= -Wno-sign-compare -O0
__drv_aic-y += aic_btusb.o aic_btusb_compat.o

ifeq ($(CONFIG_SUPPORT_VENDOR_APCF), y)
ccflags-$(CONFIG_SUPPORT_VENDOR_APCF) += -DCONFIG_SUPPORT_VENDOR_APCF
__drv_aic-y += aic_btusb_external_featrue.o
endif

obj-$(CONFIG_DRV_HBT_AIC_USB)= __drv_aic.o
