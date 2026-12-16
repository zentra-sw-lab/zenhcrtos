aplatform-y := i2so_platform_reg.o i2sitx_platform_reg.o \
	pcmo_platform_reg.o \
	i2si_platform_reg.o pcmi_platform_reg.o \
	wm8960-dai.o wm8960i-dai.o wm8960-for-i2si-dai.o \
	cjc8990-dai.o cjc8988-dai.o jy6311-dai.o acm8623-dai.o es9018-dai.o \
	es7243i-dai.o cl3016-dai.o hc-platform-link.o sc2601-dai.o
	
ifeq ($(CONFIG_SOC_HC17XX),y)
aplatform-y += pcmi0_platform_reg.o i2si0_platform_reg.o pdmi0_platform_reg.o tdmi_platform_reg.o i2sob_platform_reg.o i2sib_platform_reg.o pcmib_platform_reg.o pcmob_platform_reg.o i2sitxb_platform_reg.o  
endif
ifeq ($(CONFIG_SOC_HC16XX),y)
aplatform-y += pcmi0_platform_reg.o i2si0_platform_reg.o pdmi0_platform_reg.o tdmi_platform_reg.o  i2si1_platform_reg.o i2si2_platform_reg.o pcmi1_platform_reg.o pcmi2_platform_reg.o
endif

obj-y += aplatform.o
