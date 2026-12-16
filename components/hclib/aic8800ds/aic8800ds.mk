################################################################################
#
# rtl8188fu
#
################################################################################
AIC8800DS_VERSION = 017baf3e7c3a998d39def8d20deee264d5a83c79
AIC8800DS_SITE_METHOD = git
AIC8800DS_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/aic8800ds.git
AIC8800DS_DEPENDENCIES = kernel

AIC8800DS_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

AIC8800DS_INSTALL_STAGING = YES

AIC8800DS_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(AIC8800DS_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(AIC8800DS_VERSION)


AIC8800DS_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(AIC8800DS_MAKE_ENV) $(MAKE) $(AIC8800DS_MAKE_FLAGS) -C $(@D) clean
AIC8800DS_BUILD_CMDS = $(TARGET_MAKE_ENV) $(AIC8800DS_MAKE_ENV) $(MAKE) $(AIC8800DS_MAKE_FLAGS) -C $(@D) all V=1
AIC8800DS_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(AIC8800DS_MAKE_ENV) $(MAKE) $(AIC8800DS_MAKE_FLAGS) -C $(@D) install

$(eval $(generic-package))
