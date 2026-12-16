################################################################################
#
# txw901
#
################################################################################
TXW901_VERSION = 2d4e1ae8ddc0b29b6d2945e4703d41eb05c78389
TXW901_SITE_METHOD = git
TXW901_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/txw901.git
TXW901_DEPENDENCIES = kernel

TXW901_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

TXW901_INSTALL_STAGING = YES

TXW901_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(TXW901_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(TXW901_VERSION)


TXW901_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(TXW901_MAKE_ENV) $(MAKE) $(TXW901_MAKE_FLAGS) -C $(@D) clean
TXW901_BUILD_CMDS = $(TARGET_MAKE_ENV) $(TXW901_MAKE_ENV) $(MAKE) $(TXW901_MAKE_FLAGS) -C $(@D) smac
TXW901_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(TXW901_MAKE_ENV) $(MAKE) $(TXW901_MAKE_FLAGS) -C $(@D) install

$(eval $(generic-package))
