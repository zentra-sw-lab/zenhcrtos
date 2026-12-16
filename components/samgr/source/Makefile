include $(BR2_MKENTRY)
ifeq ($(skip-makefile),)

cflags-y += -I$(srctree)utils_lite/include
cflags-y += -I$(srctree)interfaces/kits/samgr
cflags-y += -I$(srctree)interfaces/kits/communication/broadcast

TARGETS = libsamgr.a

all : $(TARGETS) FORCE

src ?= $(CURDIR)

obj-y += communication/broadcast/source/
obj-y += samgr/
obj-y += bootstrap_lite/
#obj-y += test/

$(TARGETS): built-in.o
	$(Q)$(AR) -rc $@ $^

built-in.o: FORCE
	$(Q)$(MAKE) $(build)=.

install: FORCE
	install -d -m 0775 $(STAGING_DIR)/usr/include/samgr/
	cp -rf $(srctree)interfaces/kits/samgr/* $(STAGING_DIR)/usr/include/samgr/
	cp -rf $(srctree)utils_lite/include/* $(STAGING_DIR)/usr/include/samgr/
	cp -rf $(srctree)interfaces/kits/communication/broadcast/* $(STAGING_DIR)/usr/include/samgr/
	cp -rf $(srctree)samgr_rpc/*.h $(STAGING_DIR)/usr/include/samgr/
	install -D -m 0664 $(TARGETS) $(STAGING_DIR)/usr/lib/$(TARGETS)

clean: FORCE
	$(Q)$(MAKE) $(clean)=.
	-rm -f $(TARGETS)

.PHONY: FORCE

FORCE:

endif
