################################################################################
#
# ddrinit
#
################################################################################
DDRINIT_VERSION = 9afc3881b5bc87e598945cd5f02a85c751130c47 
DDRINIT_SITE_METHOD = git
DDRINIT_SITE = ssh://git@hichiptech.gitlab.com:33888/hcrtos_sdk/ddrinit.git

DDRINIT_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

DDRINIT_INSTALL_STAGING = YES

DDRINIT_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(DDRINIT_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(DDRINIT_VERSION)


DDRINIT_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(DDRINIT_MAKE_ENV) $(MAKE) $(DDRINIT_MAKE_FLAGS) -C $(@D) clean
DDRINIT_BUILD_CMDS = $(TARGET_MAKE_ENV) $(DDRINIT_MAKE_ENV) $(MAKE) $(DDRINIT_MAKE_FLAGS) -C $(@D) all
DDRINIT_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(DDRINIT_MAKE_ENV) $(MAKE) $(DDRINIT_MAKE_FLAGS) -C $(@D) install

$(eval $(generic-package))
