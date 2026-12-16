LIBHCAR_CP_VERSION = 3d5ce2c9bd23b0a126b9d6f4e758e0d9bcbb737c
LIBHCAR_CP_SITE_METHOD = git
LIBHCAR_CP_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libhcar-cp.git
LIBHCAR_CP_DEPENDENCIES = kernel newlib pthread
LIBHCAR_CP_RELEASE = HCRTOS

LIBHCAR_CP_SUPPORT_SEPARATE_OUTPUT = YES

LIBHCAR_CP_DEPENDENCIES = kernel newlib pthread libusb
LIBHCAR_CP_INSTALL_STAGING = YES
LIBHCAR_CP_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LIBHCAR_CP_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LIBHCAR_CP_VERSION)

LIBHCAR_CP_CONF_OPTS += -DHCRTOS=ON

define LIBHCAR_CP_INSTALL_HEADERS
	$(INSTALL) -d $(STAGING_DIR)/usr/include/hcar
	$(INSTALL) $(@D)/Include/* -m 0666 $(STAGING_DIR)/usr/include/hcar
endef

define LIBHCAR_CP_POST_BUILD
	$(TARGET_CROSS)strip -g -S -d $(@D)/libhcar-cp.a
endef

LIBHCAR_CP_POST_BUILD_HOOKS += LIBHCAR_CP_POST_BUILD

LIBHCAR_CP_POST_INSTALL_TARGET_HOOKS += LIBHCAR_CP_INSTALL_HEADERS

$(eval $(cmake-package))
