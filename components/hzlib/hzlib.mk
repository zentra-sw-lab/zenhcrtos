HZLIB_VERSION = 1.2.11
HZLIB_SOURCE = zlib-$(HZLIB_VERSION).tar.xz
HZLIB_SITE = http://zlib.net

define HZLIB_CONFIGURE_CMDS
     (cd $(@D); rm -rf config.cache; \
     $(TARGET_CONFIGURE_ARGS) \
     $(TARGET_CONFIGURE_OPTS) \
     CFLAGS="$(TARGET_CFLAGS) $(HZLIB_PIC) -Wno-implicit-fallthrough" \
	 LDFLAGS="$(TARGET_LDFLAGS)"\
     ./configure \
     $(HZLIB_SHARED) \
     --prefix=/usr \
	 )
endef

define HOST_HZLIB_CONFIGURE_CMDS
     (cd $(@D); rm -rf config.cache; \
     CFLAGS="$(HZLIB_PIC) -Wno-implicit-fallthrough" \
     ./configure \
     $(HZLIB_SHARED) \
     --prefix=$(HOST_DIR) \
	 )
endef

define HZLIB_BUILD_CMDS
	$(MAKE) -C $(@D)
endef

define HOST_HZLIB_BUILD_CMDS
	$(MAKE) -C $(@D)
endef

define HZLIB_INSTALL_STAGING_CMDS
    $(MAKE1) -C $(@D) DESTDIR=$(STAGING_DIR) LDCONFIG=true install
endef

define HOST_HZLIB_INSTALL_CMDS
    $(MAKE1) -C $(@D) LDCONFIG=true install
endef

$(eval $(generic-package))
$(eval $(host-generic-package))
