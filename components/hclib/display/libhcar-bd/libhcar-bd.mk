LIBHCAR_BD_SUPPORT_SEPARATE_OUTPUT = YES
LIBHCAR_BD_INSTALL_STAGING = YES
LIBHCAR_BD_DEPENDENCIES = kernel newlib pthread libusb protobuf hudi
LIBHCAR_BD_EXTRACT_CMDS = \
	rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/hclib/display/libhcar-bd/source/ $(@D)

ifeq ($(BR2_PACKAGE_WOLFSSL),y)
LIBHCAR_BD_DEPENDENCIES += wolfssl
endif

ifeq ($(BR2_PACKAGE_LIBOPENSSL),y)
LIBHCAR_BD_DEPENDENCIES += libopenssl
endif

LIBHCAR_BD_CONF_OPTS += \
	-D__HCRTOS__=ON \
	-DBD_BUILD_SHARED=OFF \
	-DBD_BUILD_STATIC=ON \
	-DBD_BUILD_DEMO=ON \
	-DBD_BUILD_BD_DEMO=ON \
	-DBD_ENABLE_WIRELESS=OFF \
	-DBD_ENABLE_HID_INPUT=ON \
	-DBD_USE_HUDI=ON

define LIBHCAR_BD_INSTALL_HEADERS
	$(INSTALL) -d $(STAGING_DIR)/usr/include/hcar
	$(INSTALL) $(@D)/include/*.h -m 0666 $(STAGING_DIR)/usr/include/hcar
endef

LIBHCAR_BD_POST_INSTALL_STAGING_HOOKS += LIBHCAR_BD_INSTALL_HEADERS

$(eval $(cmake-package))
