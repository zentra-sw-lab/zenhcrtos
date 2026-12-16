LIBHCAR_HI_SUPPORT_SEPARATE_OUTPUT = YES
LIBHCAR_HI_INSTALL_STAGING = YES
LIBHCAR_HI_DEPENDENCIES = kernel newlib pthread libusb cjson jsoncpp libxml2
LIBHCAR_HI_EXTRACT_CMDS = \
	rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/hclib/display/libhcar-hi/source/ $(@D)

ifeq ($(BR2_PACKAGE_WOLFSSL),y)
LIBHCAR_HI_DEPENDENCIES += wolfssl
endif

ifeq ($(BR2_PACKAGE_LIBOPENSSL),y)
LIBHCAR_HI_DEPENDENCIES += libopenssl
endif

LIBHCAR_HI_CONF_OPTS += \
	-D__HCRTOS__=ON \
	-DHICAR_BUILD_SHARED=OFF \
	-DHICAR_BUILD_STATIC=ON \
	-DHICAR_BUILD_HICAR_DEMO=OFF

$(eval $(cmake-package))
