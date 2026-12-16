LIBHCAR_AA_VERSION = 0eca60a7aa943d4fbd7c76c1f81bd647720f9deb
LIBHCAR_AA_SITE_METHOD = git
LIBHCAR_AA_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libhcar-aa.git
LIBHCAR_AA_DEPENDENCIES = kernel newlib pthread
LIBHCAR_AA_RELEASE = HCRTOS

LIBHCAR_AA_SUPPORT_SEPARATE_OUTPUT = YES

LIBHCAR_AA_DEPENDENCIES = kernel newlib pthread libusb
LIBHCAR_AA_INSTALL_STAGING = YES
#LIBHCAR_AA_BUILD_TYPE = Release
LIBHCAR_AA_BUILD_TYPE = RelWithDebInfo

LIBHCAR_AA_EXTRACT_CMDS = \
	if [ -d $(TOPDIR)/components/hclib/display/libhcar-aa/source ]; then \
		echo "exist Source"; \
		rm $(@D) -rf && rsync -au --chmod=u=rwX,go=rX --include .git $(TOPDIR)/components/hclib/display/libhcar-aa/source/ $(@D); \
	else \
		git -C $(@D) init; \
		git -C $(@D) remote add origin $(LIBHCAR_AA_SITE); \
		git -C $(@D) fetch; \
		git -C $(@D) checkout $(LIBHCAR_AA_VERSION); \
	fi

ifeq ($(BR2_PACKAGE_WOLFSSL),y)
LIBHCAR_AA_DEPENDENCIES += wolfssl
endif

ifeq ($(BR2_PACKAGE_LIBOPENSSL),y)
LIBHCAR_AA_DEPENDENCIES += libopenssl
endif

LIBHCAR_AA_CONF_OPTS += -DHCRTOS=ON

define LIBHCAR_AA_INSTALL_HEADERS
	$(INSTALL) -d $(STAGING_DIR)/usr/include/hcar
	$(INSTALL) $(@D)/include/* -m 0666 $(STAGING_DIR)/usr/include/hcar

	$(INSTALL) -D -m 0664 $(@D)/include/* $(PREBUILT_BASE_DIR)/usr/include/hcar
	$(INSTALL) -D -m 0664 $(@D)/libhcar-aa.a $(PREBUILT_ARCH_DIR)/usr/lib/libhcar-aa.a
endef

define LIBHCAR_AA_POST_BUILD
	$(TARGET_CROSS)strip -g -S -d $(@D)/libhcar-aa.a
endef

LIBHCAR_AA_POST_BUILD_HOOKS += LIBHCAR_AA_POST_BUILD

LIBHCAR_AA_POST_INSTALL_TARGET_HOOKS += LIBHCAR_AA_INSTALL_HEADERS

$(eval $(cmake-package))
