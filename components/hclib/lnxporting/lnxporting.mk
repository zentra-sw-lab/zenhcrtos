################################################################################
#
# lnxporting
#
################################################################################
LNXPORTING_VERSION = 460d8cd87171fd738f287654e001d745f06408a1
LNXPORTING_SITE_METHOD = git
LNXPORTING_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/linux-porting.git
LNXPORTING_DEPENDENCIES = kernel

LNXPORTING_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

LNXPORTING_INSTALL_STAGING = YES

LNXPORTING_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LNXPORTING_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LNXPORTING_VERSION)

define LNXPORTING_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(LNXPORTING_MAKE_ENV) $(MAKE) $(LNXPORTING_MAKE_FLAGS) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(LNXPORTING_MAKE_ENV) $(MAKE) $(LNXPORTING_MAKE_FLAGS) -C $(@D) all
	if [ "$(CONFIG_NET)" = "y" ]; then \
		$(TARGET_MAKE_ENV) $(LNXPORTING_MAKE_ENV) $(MAKE) $(LNXPORTING_MAKE_FLAGS) CONFIG_NET_NETLINK=$(CONFIG_NET) -C $(@D) clean ; \
		$(TARGET_MAKE_ENV) $(LNXPORTING_MAKE_ENV) $(MAKE) $(LNXPORTING_MAKE_FLAGS) CONFIG_NET_NETLINK=$(CONFIG_NET) -C $(@D) all ; \
	fi
endef

define LNXPORTING_INSTALL_STAGING_CMDS
	$(TARGET_MAKE_ENV) $(LNXPORTING_MAKE_ENV) $(MAKE) $(LNXPORTING_MAKE_FLAGS) -C $(@D) install
	if [ "$(CONFIG_NET)" = "y" ]; then \
		$(TARGET_MAKE_ENV) $(LNXPORTING_MAKE_ENV) $(MAKE) $(LNXPORTING_MAKE_FLAGS) CONFIG_NET_NETLINK=$(CONFIG_NET) -C $(@D) install; \
	fi
endef

define LNXPORTING_CLEAN_CMDS
	$(TARGET_MAKE_ENV) $(LNXPORTING_MAKE_ENV) $(MAKE) $(LNXPORTING_MAKE_FLAGS) -C $(@D) clean
	if [ "$(CONFIG_NET)" = "y" ]; then \
		$(TARGET_MAKE_ENV) $(LNXPORTING_MAKE_ENV) $(MAKE) $(LNXPORTING_MAKE_FLAGS) CONFIG_NET_NETLINK=$(CONFIG_NET) -C $(@D) clean; \
	fi
endef

$(eval $(generic-package))
