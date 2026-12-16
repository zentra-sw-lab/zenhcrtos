################################################################################
#
# rtl8822cu
#
################################################################################
RTL8822CU_VERSION = bdc9ba9680394d9b54bd4aa9122a9cc11872c270
RTL8822CU_SITE_METHOD = git
RTL8822CU_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/rtl8822cu.git
RTL8822CU_DEPENDENCIES = kernel

RTL8822CU_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

RTL8822CU_INSTALL_STAGING = YES

RTL8822CU_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(RTL8822CU_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(RTL8822CU_VERSION)


RTL8822CU_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(RTL8822CU_MAKE_ENV) $(MAKE) $(RTL8822CU_MAKE_FLAGS) -C $(@D) clean
RTL8822CU_BUILD_CMDS = $(TARGET_MAKE_ENV) $(RTL8822CU_MAKE_ENV) $(MAKE) $(RTL8822CU_MAKE_FLAGS) -C $(@D) all
RTL8822CU_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(RTL8822CU_MAKE_ENV) $(MAKE) $(RTL8822CU_MAKE_FLAGS) -C $(@D) install

$(eval $(generic-package))
