################################################################################
#
# CoreMark
#
################################################################################

COREMARK_VERSION = 1.10
COREMARK_SITE = https://gitee.com/hustxsl/coremark/archive/refs/tags
COREMARK_SOURCE = v$(COREMARK_VERSION).tar.gz
COREMARK_LICENSE = Apache-2.0
COREMARK_LICENSE_FILES = LICENSE.md

COREMARK_MAKE_FLAGS ?= \
	CROSS_COMPILE=$(TARGET_CROSS) CXXFLAGS="$(TARGET_CXXFLAGS)" CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"

COREMARK_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(COREMARK_MAKE_ENV) $(MAKE) $(COREMARK_MAKE_FLAGS) -C $(@D) clean
COREMARK_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(COREMARK_MAKE_ENV) $(MAKE) -C $(@D) install

COREMARK_BUILD_CMDS = \
	$(TARGET_MAKE_ENV) $(APPS_KIDEV_MAKE_ENV) $(MAKE) $(APPS_KIDEV_MAKE_FLAGS) -C $(@D) all

$(eval $(generic-package))
