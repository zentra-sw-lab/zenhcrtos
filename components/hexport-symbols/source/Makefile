include $(BR2_MKENTRY)
ifeq ($(skip-makefile),)

__hexport-y += hexport-kernel.o
__hexport-$(BR2_PACKAGE_CJSON) += hexport-cjson.o
__hexport-$(BR2_PACKAGE_WOLFSSL) += hexport-wolfssl.o
__hexport-$(BR2_PACKAGE_PTHREAD) += hexport-pthread.o
__hexport-$(BR2_PACKAGE_LIBCURL) += hexport-libcurl.o
__hexport-$(BR2_PACKAGE_PCRE) += hexport-pcre.o
__hexport-$(BR2_PACKAGE_HCCAST) += hexport-hccast.o
__hexport-$(BR2_PACKAGE_HCCAST2) += hexport-hccast2.o

obj-y += __hexport.o

TARGETS := libhexport-symbols.a

all : $(TARGETS) FORCE

$(TARGETS): built-in.o
	$(Q)rm -f $@
	$(Q)$(AR) -rc $@ $^

built-in.o: FORCE
	$(Q)$(MAKE) $(build)=.

install: FORCE
	install -m 0664 $(TARGETS) $(STAGING_DIR)/usr/lib/$(TARGETS)

clean: FORCE
	$(Q)$(MAKE) $(clean)=.
	rm -f $(TARGETS)
	rm -f $(OUTPUT)

.PHONY: FORCE

FORCE:

endif	# skip-makefile
