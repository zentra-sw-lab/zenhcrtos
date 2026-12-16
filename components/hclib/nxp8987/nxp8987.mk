################################################################################
#
# rtl8188fu
#
################################################################################
NXP8987_VERSION = 4fdd214ecfb1b4f4ab065bcf67ebe78cef148bf3
NXP8987_SITE_METHOD = git
NXP8987_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/nxp8987.git
NXP8987_DEPENDENCIES = kernel

NXP8987_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

NXP8987_INSTALL_STAGING = YES

NXP8987_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(NXP8987_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(NXP8987_VERSION)


NXP8987_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(NXP8987_MAKE_ENV) $(MAKE) $(NXP8987_MAKE_FLAGS) -C $(@D)/wlan_src clean
NXP8987_BUILD_CMDS = $(TARGET_MAKE_ENV) $(NXP8987_MAKE_ENV) $(MAKE) $(NXP8987_MAKE_FLAGS) -C $(@D)/wlan_src all
NXP8987_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(NXP8987_MAKE_ENV) $(MAKE) $(NXP8987_MAKE_FLAGS) -C $(@D)/wlan_src install

$(eval $(generic-package))
