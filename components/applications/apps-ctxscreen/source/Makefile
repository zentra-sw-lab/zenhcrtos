include $(BR2_MKENTRY)
ifeq ($(skip-makefile),)

include $(BR2_MKLINK)

# Strip quotes and then whitespaces
qstrip=$(strip $(subst ",,$(1)))
#"))

target-y := $(call qstrip,$(CONFIG_APPS_NAME))

all : $(target-y).bin FORCE

ifeq ($(BR2_PACKAGE_APPS_CTXSCREEN_MEDIA_TCP),y)
cflags-y += -DCTXSCREEN_APP_MEDIA_TRANSPORT=CTXSCREEN_MEDIA_TRANSPORT_TCP
else
cflags-y += -DCTXSCREEN_APP_MEDIA_TRANSPORT=CTXSCREEN_MEDIA_TRANSPORT_UDP
endif

CTXSCREEN_APP_AUDIO_CODEC ?= 0
cflags-y += -DCTXSCREEN_APP_AUDIO_CODEC=$(CTXSCREEN_APP_AUDIO_CODEC)
cflags-y += -I$(src)/libctxscreen -I$(STAGING_DIR)/usr/include/lvgl

ctxscreen-app-y = main.o player.o status_screen.o receiver_module.o receiver_exports.o wmnt_thread.o
obj-y += ctxscreen-app.o

$(target-y).bin: $(target-y).out
	$(OBJCOPY) $(objcopy-flags-y) -O binary $< $@

$(target-y).out: built-in.o
	$(Q)$(CC) -E $(overlay-ldscript-flags-y) $(dynload-ldscript-flags-y) -P - < $(TOPDIR)/components/ld/ldscript-overlay.ld -o ldscript-overlay.ld
	$(Q)$(LD) $(ldflags-y) -o $@ -Map $@.map --start-group $^ $(ldlibs-y) --whole-archive $(wholearchivelibs-y) --no-whole-archive --end-group
	$(Q)OBJCOPY=$(OBJCOPY) $(TOPDIR)/build/tools/gdb-add-index $@

built-in.o: FORCE
	$(Q)$(MAKE) $(build)=.

install: FORCE
	install -D -m 0644 libctxscreen/ctxscreen.mod $(IMAGES_DIR)/fs-partition1-root/ctxscreen.mod
	install -D -m 0644 receiver-info.txt $(IMAGES_DIR)/fs-partition1-root/ctxscreen.txt
	install -m 0664 $(target-y).out $(IMAGES_DIR)/
	install -m 0664 $(target-y).out.map $(IMAGES_DIR)/
	install -m 0664 $(target-y).bin $(IMAGES_DIR)/

clean: FORCE
	$(Q)$(MAKE) $(clean)=.
	-rm -f $(target-y).out
	-rm -f $(target-y).out.map
	-rm -f $(target-y).bin

.PHONY: FORCE

FORCE:

endif
