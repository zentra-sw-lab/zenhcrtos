################################################################################
#
# rtl8733bu
#
################################################################################
ifeq ($(BR2_PACKAGE_RTL8733BU_202205),y)
RTL8733BU2022_VERSION = 501f5c7a4f332156794f3001f754502522469382
RTL8733BU_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/rtl8733bu.git
else
RTL8733BU2024_VERSION = 9a840a3ed86b9775419719bb5ca170bd5722324c
RTL8733BU_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/rtl8733bu-202409.git
endif
RTL8733BU_VERSION = $(RTL8733BU2022_VERSION)$(RTL8733BU2024_VERSION)
RTL8733BU_SITE_METHOD = git
RTL8733BU_DEPENDENCIES = kernel

RTL8733BU_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

RTL8733BU_INSTALL_STAGING = YES

RTL8733BU_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(RTL8733BU_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(RTL8733BU_VERSION)


RTL8733BU_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(RTL8733BU_MAKE_ENV) $(MAKE) $(RTL8733BU_MAKE_FLAGS) -C $(@D) clean
RTL8733BU_BUILD_CMDS = $(TARGET_MAKE_ENV) $(RTL8733BU_MAKE_ENV) $(MAKE) $(RTL8733BU_MAKE_FLAGS) -C $(@D) all
RTL8733BU_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(RTL8733BU_MAKE_ENV) $(MAKE) $(RTL8733BU_MAKE_FLAGS) -C $(@D) install

$(eval $(generic-package))
