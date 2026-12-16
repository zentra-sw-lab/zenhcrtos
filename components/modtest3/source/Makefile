include $(BR2_MKENTRY)
ifeq ($(skip-makefile),)

ifeq ($(BR2_PACKAGE_MODTEST3),m)
include $(BR2_HMODULE_RULES)
endif

obj-y += src/

ifeq ($(HMODULE),ON)
TARGETS := modtest3.mod
OUTPUT := modtest3.cmod
else
TARGETS := libmodtest3.a
endif

all : $(TARGETS) FORCE

$(TARGETS): built-in.o
	$(Q)rm -f $@
ifeq ($(HMODULE),ON)
	$(Q)$(LD) $(ldflags-y) $(hmodule_ldflags) -r -T $(TOPDIR)/components/ld/kmodule.ld $^ -o $@
else
	$(Q)$(AR) -rc $@ $^
endif

built-in.o: FORCE
	$(Q)$(MAKE) $(build)=.

install: FORCE
	install -d -m 0775 $(STAGING_DIR)/usr/lib
	install -d -m 0775 $(STAGING_DIR)/usr/include
	cp -vf $(srctree)src/modtest3.h $(STAGING_DIR)/usr/include
ifeq ($(HMODULE),ON)
	$(TOPDIR)/build/tools/module_post_process.sh $(TARGETS) $(OUTPUT) $(BR2_HMODULE_COMPRESS_ALGO) $(shell date +%y%m%d%H%M)
	install -m 0664 $(OUTPUT) $(IMAGES_DIR)/fs-partition1-root/$(OUTPUT)
else
	install -m 0664 $(TARGETS) $(STAGING_DIR)/usr/lib/$(TARGETS)
endif

clean: FORCE
	$(Q)$(MAKE) $(clean)=.
	rm -f $(TARGETS)
	rm -f $(OUTPUT)

.PHONY: FORCE

FORCE:

endif	# skip-makefile
