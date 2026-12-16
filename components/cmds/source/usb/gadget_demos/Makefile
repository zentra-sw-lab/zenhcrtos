cflags-y += -Wno-sign-compare
cflags-y += -I$(src)

gadget-demos-y =

gadget-demos-$(CONFIG_CMDS_USB_GADGET_DEMO_CDC_SERIAL) += cdc-serial/cdc_serial_loopback.o

obj-y += gadget-demos.o
