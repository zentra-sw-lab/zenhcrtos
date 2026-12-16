################################################################################
#
# libefuse
#
################################################################################
LIBEFUSE_VERSION = 8f2b563fbf21d641c7f7c50d09abb52a143d45a9
LIBEFUSE_SITE_METHOD = git
LIBEFUSE_SITE = ssh://git@hichiptech.gitlab.com:33888/hcrtos_sdk/libefuse.git
LIBEFUSE_DEPENDENCIES = kernel

LIBEFUSE_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

LIBEFUSE_INSTALL_STAGING = YES

LIBEFUSE_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LIBEFUSE_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LIBEFUSE_VERSION)

LIBEFUSE_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(LIBEFUSE_MAKE_ENV) $(MAKE) $(LIBEFUSE_MAKE_FLAGS) -C $(@D) clean
LIBEFUSE_BUILD_CMDS = $(TARGET_MAKE_ENV) $(LIBEFUSE_MAKE_ENV) $(MAKE) $(LIBEFUSE_MAKE_FLAGS) -C $(@D) all
LIBEFUSE_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(LIBEFUSE_MAKE_ENV) $(MAKE) $(LIBEFUSE_MAKE_FLAGS) \
		PREBUILT_DIR="$(STAGING_DIR)" \
		PREBUILT_COMMON_DIR="$(STAGING_DIR)" \
		-C $(@D) install

$(eval $(generic-package))
