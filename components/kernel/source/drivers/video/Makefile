cflags-y += -Wno-sign-compare -Wno-shift-negative-value

video-$(CONFIG_DRV_HCFB) += fbcmap.o fb.o

# Include chip-specific directories
obj-$(CONFIG_SOC_HC15XX) += hc16xx/
obj-$(CONFIG_SOC_HC16XX) += hc16xx/
obj-$(CONFIG_SOC_HC17XX) += hc17xx/

obj-y += video.o
