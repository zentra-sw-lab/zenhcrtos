################################################################################
#
# rtl8188fu
#
################################################################################
AIC8800D_VERSION = 5d00ed10bbf2490de8e94afa5b3781cba9878a9c
AIC8800D_SITE_METHOD = git
AIC8800D_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/aic8800d.git
AIC8800D_DEPENDENCIES = kernel

AIC8800D_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

AIC8800D_INSTALL_STAGING = YES

AIC8800D_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(AIC8800D_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(AIC8800D_VERSION)


AIC8800D_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(AIC8800D_MAKE_ENV) $(MAKE) $(AIC8800D_MAKE_FLAGS) -C $(@D) clean
AIC8800D_BUILD_CMDS = $(TARGET_MAKE_ENV) $(AIC8800D_MAKE_ENV) $(MAKE) $(AIC8800D_MAKE_FLAGS) -C $(@D) all V=1
AIC8800D_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(AIC8800D_MAKE_ENV) $(MAKE) $(AIC8800D_MAKE_FLAGS) -C $(@D) install

$(eval $(generic-package))
