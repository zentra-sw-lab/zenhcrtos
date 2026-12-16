include $(BR2_MKENTRY)
ifeq ($(skip-makefile),)

include $(BR2_MKLINK)

# Strip quotes and then whitespaces
qstrip=$(strip $(subst ",,$(1)))
#"))

target-y := $(call qstrip,$(CONFIG_APPS_NAME))

ifdef BR2_PACKAGE_PROJECTOR_LITE
	PROJECTOR_PATH = hstudio-projector-lite
else ifdef BR2_PACKAGE_PROJECTOR_SPLIT
	PROJECTOR_PATH = hstudio-projector-split
else ifdef BR2_PACKAGE_PROJECTOR_FLATTEN_FILELIST
	PROJECTOR_PATH = hstudio-projector-flatten-filelist
else ifdef BR2_PACKAGE_PROJECTOR_RAW_IMAGE
	PROJECTOR_PATH = hstudio-projector-raw-image
else
	PROJECTOR_PATH = hstudio-projector
endif

cflags-y += -I$(STAGING_DIR)/usr/include/lvgl/
cflags-y += -I$(STAGING_DIR)/usr/include/lvgl/lvgl
cflags-y += -I$(srctree)/app
cflags-y += -I$(srctree)/utils
cflags-y += -I$(srctree)/$(PROJECTOR_PATH)
cflags-y += -Wno-error=strict-prototypes
cflags-y += -O0
cflags-y += -DLV_CONF_SKIP=1

all : $(target-y).bin FORCE

main-y = main.o
main-y += ui-main.o
main-y += ui-input.o
main-y += ui-input-keypad.o
main-y += ui-input-pointer.o

obj-y += main.o
obj-y += app/
obj-y += $(PROJECTOR_PATH)/
obj-y += utils/

$(target-y).bin: $(target-y).out
	$(OBJCOPY) $(objcopy-flags-y) -O binary $< $@

$(target-y).out: built-in.o
	$(Q)$(CC) -E $(overlay-ldscript-flags-y) $(dynload-ldscript-flags-y) -P - < $(TOPDIR)/components/ld/ldscript-overlay.ld -o ldscript-overlay.ld
	$(Q)$(LD) $(ldflags-y) -o $@ -Map $@.map --start-group $^ $(ldlibs-y) --whole-archive $(wholearchivelibs-y) --no-whole-archive --end-group
	$(Q)OBJCOPY=$(OBJCOPY) $(TOPDIR)/build/tools/gdb-add-index $@

built-in.o: FORCE
	$(Q)$(MAKE) $(build)=.

install: FORCE
	install -m 0664 $(target-y).out $(IMAGES_DIR)/
	install -m 0664 $(target-y).out.map $(IMAGES_DIR)/
	install -m 0664 $(target-y).bin $(IMAGES_DIR)/
	$(Q)( \
	if test -d $(TOPDIR)/components/lv_port_pc_vscode/source; then \
		unlink $(TOPDIR)/components/lv_port_pc_vscode/source/app; \
		unlink $(TOPDIR)/components/lv_port_pc_vscode/source/utils; \
		unlink $(TOPDIR)/components/lv_port_pc_vscode/source/hstudio-ui; \
		ln -sf ../../applications/apps-hstudio-projector/source/app $(TOPDIR)/components/lv_port_pc_vscode/source/app; \
		ln -sf ../../applications/apps-hstudio-projector/source/utils $(TOPDIR)/components/lv_port_pc_vscode/source/utils; \
		ln -sf ../../applications/apps-hstudio-projector/source/$(PROJECTOR_PATH) $(TOPDIR)/components/lv_port_pc_vscode/source/hstudio-ui; \
	fi; \
	)

clean: FORCE
	$(Q)$(MAKE) $(clean)=.
	-rm -f $(target-y).out
	-rm -f $(target-y).out.map
	-rm -f $(target-y).bin

.PHONY: FORCE

FORCE:

endif
