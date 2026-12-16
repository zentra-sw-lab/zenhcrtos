LIBAIRCAST_VERSION = 0003ea6e6903d77b362b172426f419a05618ca4f
LIBAIRCAST_SITE_METHOD = git
LIBAIRCAST_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libaircast.git
LIBAIRCAST_DEPENDENCIES = kernel newlib pthread
LIBAIRCAST_RELEASE = HCRTOS

ifeq ($(BR2_PACKAGE_WOLFSSL),y)
LIBAIRCAST_DEPENDENCIES += wolfssl
endif

ifeq ($(BR2_PACKAGE_LIBOPENSSL),y)
LIBAIRCAST_DEPENDENCIES += libopenssl
endif

LIBAIRCAST_CONF_OPTS += -DHCRTOS=ON


LIBAIRCAST_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LIBAIRCAST_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LIBAIRCAST_VERSION)

define LIBAIRCAST_POST_BUILD
	$(TARGET_CROSS)strip -g -S -d $(@D)/libaircast/libaircast.a
endef

LIBAIRCAST_POST_BUILD_HOOKS += LIBAIRCAST_POST_BUILD

define LIBAIRCAST_INSTALL_PREBUILT
	$(INSTALL) -D -m 0664 $(@D)/libaircast/libaircast.a $(PREBUILT_ARCH_DIR)/usr/lib/libaircast.a
	$(INSTALL) -D -m 0664 $(@D)/include/aircast_api.h $(PREBUILT_BASE_DIR)/usr/include/aircast/aircast_api.h
	$(INSTALL) -D -m 0664 $(@D)/include/aircast_urlplay.h $(PREBUILT_BASE_DIR)/usr/include/aircast/aircast_urlplay.h
endef

LIBAIRCAST_POST_INSTALL_TARGET_HOOKS += LIBAIRCAST_INSTALL_PREBUILT

LIBAIRCAST_INSTALL_STAGING = YES

$(eval $(cmake-package))
