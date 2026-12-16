################################################################################
#
# atbm6132c
#
################################################################################
ATBM6132C_VERSION = 96d98f34997a5177dc188ba852411ad271e6c942
ATBM6132C_SITE_METHOD = git
ATBM6132C_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/atbm6132c.git
ATBM6132C_DEPENDENCIES = kernel

ATBM6132C_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"
		

ATBM6132C_INSTALL_STAGING = YES

ATBM6132C_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(ATBM6132C_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(ATBM6132C_VERSION)


ATBM6132C_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(ATBM6132C_MAKE_ENV) $(MAKE) $(ATBM6132C_MAKE_FLAGS) -C $(@D) clean
ATBM6132C_BUILD_CMDS = $(TARGET_MAKE_ENV) $(ATBM6132C_MAKE_ENV) $(MAKE) $(ATBM6132C_MAKE_FLAGS) -C $(@D) all
ATBM6132C_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(ATBM6132C_MAKE_ENV) $(MAKE) $(ATBM6132C_MAKE_FLAGS) -C $(@D) install

$(eval $(generic-package))
