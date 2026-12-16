LIBYOUTUBE_VERSION = 39cd6df3b1225a6166eba93186305d22828e1dc0
LIBYOUTUBE_SITE_METHOD = git
LIBYOUTUBE_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libyoutube.git
LIBYOUTUBE_DEPENDENCIES = kernel newlib pthread wolfssl libcurl cjson pcre hccast
LIBYOUTUBE_RELEASE = HCRTOS

LIBYOUTUBE_CONF_OPTS += -DHCRTOS=ON

LIBYOUTUBE_EXTRACT_CMDS = \
    if [ -d $(TOPDIR)/components/hclib/display/libyoutube/source ]; then \
        echo "exist Source"; \
        rm $(@D) -rf && rsync -au --chmod=u=rwX,go=rX --include .git $(TOPDIR)/components/hclib/display/libyoutube/source/ $(@D); \
    else \
        echo "not exist Source"; \
        git -C $(@D) init; \
        git -C $(@D) remote add origin $(LIBYOUTUBE_SITE); \
        git -C $(@D) fetch; \
        git -C $(@D) checkout master && \
        git -C $(@D) checkout $(LIBYOUTUBE_VERSION); \
    fi

LIBYOUTUBE_CONF_OPTS += -DYOUTUBE_BUILD_VERSION=$(shell date +%y%m%d%H)
LIBYOUTUBE_CONF_OPTS += -DPROJECT_TOPDIR="$(TOPDIR)"

ifeq ($(BR2_PACKAGE_DISP_IPTV_YT),m)
LIBYOUTUBE_CONF_OPTS += -DHMODULE=ON
LIBYOUTUBE_CONF_OPTS += -DPROJECT_MODULE_CFLAGS="$(TARGET_MODULE_CFLAGS)"
LIBYOUTUBE_CONF_OPTS += -DPROJECT_MODULE_LDFLAGS="$(TARGET_MODULE_LDFLAGS)"

define LIBYOUTUBE_INSTALL_PREBUILT
    $(TOPDIR)/build/tools/module_post_process.sh $(@D)/libiptv-yt.mod $(@D)/libiptv-yt.cmod $(BR2_HMODULE_COMPRESS_ALGO) $(shell date +%y%m%d%H)
    $(INSTALL) -D -m 0664 $(@D)/libiptv-yt.cmod $(PREBUILT_ARCH_DIR)/usr/lib/libiptv-yt.cmod
endef

else

define LIBYOUTUBE_INSTALL_PREBUILT
    #$(INSTALL) -D -m 0664 $(@D)/include/yt/iptv_inter_yt_api.h $(PREBUILT_ARCH_DIR)/usr/include/yt/iptv_inter_yt_api.h
    $(INSTALL) -D -m 0664 $(@D)/libiptv-yt.a $(PREBUILT_ARCH_DIR)/usr/lib/libiptv-yt.a
endef

define LIBYOUTUBE_POST_BUILD
    $(TARGET_CROSS)strip -g -S -d $(@D)/libiptv-yt.a
endef
LIBYOUTUBE_POST_BUILD_HOOKS += LIBYOUTUBE_POST_BUILD

endif

LIBYOUTUBE_POST_INSTALL_TARGET_HOOKS += LIBYOUTUBE_INSTALL_PREBUILT

LIBYOUTUBE_INSTALL_STAGING = YES

$(eval $(cmake-package))
