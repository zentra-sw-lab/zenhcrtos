################################################################################
#
# libhcpng - HC PNG Decoder Library
#
################################################################################

LIBHCPNG_VERSION =
LIBHCPNG_SITE_METHOD = UNDEFINED
LIBHCPNG_SITE = UNDEFINED
LIBHCPNG_LICENSE = PROPRIETARY
LIBHCPNG_CONF_OPTS += -DHCRTOS=ON
LIBHCPNG_INSTALL_STAGING = YES
LIBHCPNG_DEPENDENCIES += kernel

LIBHCPNG_BUILD_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/libhcpng/source/ $(@D)
LIBHCPNG_EXTRACT_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/libhcpng/source/ $(@D)

ifeq ($(CONFIG_SOC_HC17XX),y)
LIBHCPNG_CONF_OPTS += -DCONFIG_SOC_HC17XX=ON
endif

$(eval $(cmake-package))
