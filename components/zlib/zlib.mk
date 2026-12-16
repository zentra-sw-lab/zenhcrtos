ZLIB_VERSION = 1.2.11
ZLIB_SOURCE = zlib-$(ZLIB_VERSION).tar.xz
ZLIB_SITE = http://zlib.net

define ZLIB_CONFIGURE_CMDS
     (cd $(@D); rm -rf config.cache; \
     $(TARGET_CONFIGURE_ARGS) \
     $(TARGET_CONFIGURE_OPTS) \
     CFLAGS="$(TARGET_CFLAGS) $(ZLIB_PIC) -Wno-implicit-fallthrough" \
	 LDFLAGS="$(TARGET_LDFLAGS)"\
     ./configure \
     $(ZLIB_SHARED) \
     --prefix=/usr \
	 )
endef

define HOST_ZLIB_CONFIGURE_CMDS
     (cd $(@D); rm -rf config.cache; \
     CFLAGS="$(ZLIB_PIC) -Wno-implicit-fallthrough" \
     ./configure \
     $(ZLIB_SHARED) \
     --prefix=$(HOST_DIR) \
	 )
endef

define ZLIB_BUILD_CMDS
	$(MAKE) -C $(@D)
endef

define HOST_ZLIB_BUILD_CMDS
	$(MAKE) -C $(@D)
endef

define ZLIB_INSTALL_STAGING_CMDS
    $(MAKE1) -C $(@D) DESTDIR=$(STAGING_DIR) LDCONFIG=true install
endef

define HOST_ZLIB_INSTALL_CMDS
    $(MAKE1) -C $(@D) LDCONFIG=true install
endef

$(eval $(generic-package))
$(eval $(host-generic-package))
