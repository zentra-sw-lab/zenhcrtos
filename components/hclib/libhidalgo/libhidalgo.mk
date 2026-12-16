LIBHIDALGO_VERSION = c30929e7f3e1e18fe6cfdd1222fe50fa3852931b
LIBHIDALGO_SITE_METHOD = git
LIBHIDALGO_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libhidalgo.git
LIBHIDALGO_DEPENDENCIES = kernel newlib pthread
LIBHIDALGO_RELEASE = HCRTOS

LIBHIDALGO_CONF_OPTS += -DHCRTOS=ON
LIBHIDALGO_INSTALL_STAGING = YES

LIBHIDALGO_EXTRACT_CMDS = \
	if [ -d $(TOPDIR)/components/hclib/libhidalgo/source ]; then \
		echo "exist Source"; \
		rm $(@D) -rf && rsync -au --chmod=u=rwX,go=rX --include .git $(TOPDIR)/components/hclib/libhidalgo/source/ $(@D); \
	else \
		git -C $(@D) init; \
		git -C $(@D) remote add origin $(LIBHIDALGO_SITE); \
		git -C $(@D) fetch; \
		git -C $(@D) checkout $(LIBHIDALGO_VERSION); \
	fi

define LIBHIDALGO_INSTALL_HEADERS
	$(INSTALL) -d $(PREBUILT_BASE_DIR)/usr/include/hidalgo
	$(INSTALL) $(@D)/inc/* -m 0666 $(PREBUILT_BASE_DIR)/usr/include/hidalgo
	$(INSTALL) -D -m 0664 $(@D)/libhidalgo.a $(PREBUILT_ARCH_DIR)/usr/lib/libhidalgo.a
endef

define LIBHIDALGO_POST_BUILD
	$(TARGET_CROSS)strip -g -S -d $(@D)/libhidalgo.a
endef

LIBHIDALGO_POST_INSTALL_TARGET_HOOKS += LIBHIDALGO_INSTALL_HEADERS
LIBHIDALGO_POST_BUILD_HOOKS += LIBHIDALGO_POST_BUILD

$(eval $(cmake-package))
