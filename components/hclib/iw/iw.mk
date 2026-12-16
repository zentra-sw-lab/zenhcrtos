################################################################################
#
# iw
#
################################################################################

IW_VERSION = ac8f07cfa178db9321e6599b048579d9dc33a132
IW_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/iw.git
IW_SITE_METHOD = git
IW_LICENSE = ISC
IW_LICENSE_FILES = COPYING
IW_CPE_ID_VENDOR = kernel
IW_DEPENDENCIES = libnl
IW_MAKE_ENV = \
	$(TARGET_MAKE_ENV)

IW_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(IW_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(IW_VERSION)

define IW_BUILD_CMDS
	$(IW_MAKE_ENV) $(TARGET_CONFIGURE_OPTS) $(MAKE) -C $(@D)
endef

define IW_INSTALL_TARGET_CMDS
	$(IW_MAKE_ENV) $(MAKE) -C $(@D) DESTDIR=$(TARGET_DIR) install
	$(INSTALL) -D -m 777 $(@D)/libiwcmd.a ${PREBUILT_ARCH_DIR}/usr/lib/libiwcmd.a
endef

$(eval $(generic-package))
