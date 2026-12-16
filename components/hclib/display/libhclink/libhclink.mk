LIBHCLINK_VERSION = 0e21b29082e684b17b9b66e390cab7eebdcaf743
LIBHCLINK_SITE_METHOD = git
LIBHCLINK_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libhclink.git
LIBHCLINK_DEPENDENCIES = kernel newlib pthread
LIBHCLINK_RELEASE = HCRTOS

LIBHCLINK_CONF_OPTS += -DHCRTOS=ON

LIBHCLINK_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LIBHCLINK_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LIBHCLINK_VERSION)

define LIBHCLINK_POST_BUILD
	$(TARGET_CROSS)strip -g -S -d $(@D)/libhclink.a
endef

LIBHCLINK_POST_BUILD_HOOKS += LIBHCLINK_POST_BUILD

LIBHCLINK_INSTALL_STAGING = YES

$(eval $(cmake-package))
