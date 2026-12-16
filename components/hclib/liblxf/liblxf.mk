################################################################################
#
# lxf
#
################################################################################

LIBLXF_VERSION = 8953450
LIBLXF_SITE_METHOD = git
LIBLXF_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/liblxf.git
LIBLXF_DEPENDENCIES = kernel

LIBLXF_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

LIBLXF_INSTALL_STAGING = YES

LIBLXF_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LIBLXF_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LIBLXF_VERSION)

LIBLXF_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(LIBLXF_MAKE_ENV) $(MAKE) $(LIBLXF_MAKE_FLAGS) -C $(@D) clean
LIBLXF_BUILD_CMDS = $(TARGET_MAKE_ENV) $(LIBLXF_MAKE_ENV) $(MAKE) $(LIBLXF_MAKE_FLAGS) -C $(@D) all
LIBLXF_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(LIBLXF_MAKE_ENV) $(MAKE) $(LIBLXF_MAKE_FLAGS) -C $(@D) install

$(eval $(generic-package))
