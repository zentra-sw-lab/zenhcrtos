LIBDRC_VERSION = 3144a0064006fb8e464dfd487d42f06cf58fdefd
LIBDRC_SITE_METHOD = git
LIBDRC_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libdrc.git
LIBDRC_LICENSE = LGPL-2.0+
LIBDRC_LICENSE_FILES = COPYING
LIBDRC_CONF_OPTS = 
LIBDRC_DEPENDENCIES +=  kernel

LIBDRC_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LIBDRC_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LIBDRC_VERSION)


LIBDRC_INSTALL_STAGING = YES

LIBDRC_INSTALL_STAGING_OPTS = DESTDIR=$(STAGING_DIR)


LIBDRC_CONF_OPTS += -D__HCRTOS__=ON

define LIBDRC_INSTALL_PREBUILTS
	mkdir -p $(PREBUILT_ARCH_DIR)/usr/lib
	cp -avrf $(@D)/libdrc.a $(PREBUILT_ARCH_DIR)/usr/lib/libdrc.a
endef

LIBDRC_POST_INSTALL_STAGING_HOOKS += LIBDRC_INSTALL_PREBUILTS

$(eval $(cmake-package))
