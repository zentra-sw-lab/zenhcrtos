MODTEST1_VERSION =
MODTEST1_SITE_METHOD = UNDEFINED
MODTEST1_SITE = UNDEFINED
MODTEST1_LICENSE = LGPL-2.0+
MODTEST1_LICENSE_FILES = COPYING
MODTEST1_INSTALL_STAGING = YES

MODTEST1_BUILD_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/modtest1/source/ $(@D)
MODTEST1_EXTRACT_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/modtest1/source/ $(@D)

MODTEST1_DEPENDENCIES += kernel

MODTEST1_CONF_OPTS += -DHCRTOS=ON
MODTEST1_CONF_OPTS += -DPROJECT_TOP_DIR="$(TOPDIR)"
ifeq ($(BR2_PACKAGE_MODTEST1),m)
MODTEST1_CONF_OPTS += -DHMODULE=ON
MODTEST1_CONF_OPTS += -DPROJECT_MODULE_CFLAGS="$(TARGET_MODULE_CFLAGS)"
MODTEST1_CONF_OPTS += -DPROJECT_MODULE_LDFLAGS="$(TARGET_MODULE_LDFLAGS)"

define MODTEST1_INSTALL_MODULE
	$(TOPDIR)/build/tools/module_post_process.sh $(@D)/modtest1.mod $(@D)/modtest1.cmod $(BR2_HMODULE_COMPRESS_ALGO) $(shell date +%y%m%d%H%M)
	$(INSTALL) $(@D)/modtest1.cmod -m 0666 $(IMAGES_DIR)/fs-partition1-root/
endef
MODTEST1_POST_INSTALL_TARGET_HOOKS += MODTEST1_INSTALL_MODULE

endif

$(eval $(cmake-package))
