MODTEST2_VERSION =
MODTEST2_SITE_METHOD = UNDEFINED
MODTEST2_SITE = UNDEFINED
MODTEST2_LICENSE = LGPL-2.0+
MODTEST2_LICENSE_FILES = COPYING
MODTEST2_INSTALL_STAGING = YES

MODTEST2_BUILD_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/modtest2/source/ $(@D)
MODTEST2_EXTRACT_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/modtest2/source/ $(@D)

MODTEST2_DEPENDENCIES += kernel modtest1

MODTEST2_CONF_OPTS += -DHCRTOS=ON
MODTEST2_CONF_OPTS += -DPROJECT_TOP_DIR="$(TOPDIR)"
ifeq ($(BR2_PACKAGE_MODTEST2),m)
MODTEST2_CONF_OPTS += -DHMODULE=ON
MODTEST2_CONF_OPTS += -DPROJECT_MODULE_CFLAGS="$(TARGET_MODULE_CFLAGS)"
MODTEST2_CONF_OPTS += -DPROJECT_MODULE_LDFLAGS="$(TARGET_MODULE_LDFLAGS)"

define MODTEST2_INSTALL_MODULE
	$(TOPDIR)/build/tools/module_post_process.sh $(@D)/modtest2.mod $(@D)/modtest2.cmod $(BR2_HMODULE_COMPRESS_ALGO) $(shell date +%y%m%d%H%M)
	$(INSTALL) $(@D)/modtest2.cmod -m 0666 $(IMAGES_DIR)/fs-partition1-root/
endef
MODTEST2_POST_INSTALL_TARGET_HOOKS += MODTEST2_INSTALL_MODULE

endif

$(eval $(cmake-package))
