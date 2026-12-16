CC=mipsel-linux-android-g++

LDFLAGS := -lpthread

INCLUDE = .
RM = rm -f

cflags-y += -g -Wall -static
cflags-$(CONFIG_CMDS_AIC_BT_TEST) += -DAIC_BT_TEST

lib_aicrf_test-$(CONFIG_CMDS_AICRF_TEST) += aic_wifi_test.o
lib_aicrf_test-$(CONFIG_CMDS_AIC_BT_TEST) += bt_test.o
obj-y += lib_aicrf_test.o
