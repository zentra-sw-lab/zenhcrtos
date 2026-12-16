################################################################################
#
# libnl
#
################################################################################
LIBNL_VERSION = 3bb4e725efee09fc9438cb727622b9ef784dcfc6
LIBNL_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libnl3.git
LIBNL_SITE_METHOD = git
LIBNL_LICENSE = LGPL-2.1+
LIBNL_LICENSE_FILES = COPYING
LIBNL_CPE_ID_VENDOR = libnl_project

LIBNL_DEPENDENCIES += kernel host-autoconf

LIBNL_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LIBNL_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LIBNL_VERSION)

LIBNL_INSTALL_STAGING = YES
LIBNL_DEPENDENCIES = #host-bison host-flex host-pkgconf
#BR2_PACKAGE_LIBNL_TOOLS=y
ifeq ($(BR2_PACKAGE_LIBNL_TOOLS),y)
LIBNL_CONF_OPTS += --enable-cli
else
LIBNL_CONF_OPTS += --disable-cli
endif

ifeq ($(BR2_PACKAGE_CHECK),y)
LIBNL_DEPENDENCIES += check
LIBNL_CONF_OPTS += --enable-unit-tests
else
LIBNL_CONF_OPTS += --disable-unit-tests
endif
LIBNL_CONF_OPTS += --disable-pthreads

define LIBNL_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 777 $(@D)/lib/.libs/libnl-3.a $(PREBUILT_ARCH_DIR)/usr/lib/libnl-3.a
	$(INSTALL) -D -m 777 $(@D)/lib/.libs/libnl-genl-3.a $(PREBUILT_ARCH_DIR)/usr/lib/libnl-genl-3.a
endef


$(eval $(autotools-package))
