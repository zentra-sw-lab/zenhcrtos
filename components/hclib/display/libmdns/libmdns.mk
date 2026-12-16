LIBMDNS_VERSION = 636e16463a133f5cee759a62295af8ade3956b11
LIBMDNS_SITE_METHOD = git
LIBMDNS_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libmdns.git
LIBMDNS_DEPENDENCIES = kernel newlib pthread
LIBMDNS_RELEASE = HCRTOS

LIBMDNS_CONF_OPTS += -DHCRTOS=ON

LIBMDNS_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LIBMDNS_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LIBMDNS_VERSION)

define LIBMDNS_POST_BUILD
	$(TARGET_CROSS)strip -g -S -d $(@D)/libmdns.a
endef

LIBMDNS_POST_BUILD_HOOKS += LIBMDNS_POST_BUILD

define LIBMDNS_INSTALL_PREBUILT
	$(INSTALL) -D -m 0664 $(@D)/libmdns.a $(PREBUILT_ARCH_DIR)/usr/lib/libmdns.a
endef

LIBMDNS_POST_INSTALL_TARGET_HOOKS += LIBMDNS_INSTALL_PREBUILT

LIBMDNS_INSTALL_STAGING = YES

$(eval $(cmake-package))
