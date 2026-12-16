################################################################################
#
# Hichip compress tools
#
################################################################################
HLZ77_VERSION = 
HLZ77_SITE_METHOD = UNDEFINED 
HLZ77_SITE = UNDEFINED
HLZ77_LICENSE = LGPL-2.0+
HLZ77_LICENSE_FILES = COPYING
HLZ77_INSTALL_STAGING = YES

HOST_HLZ77_BUILD_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/hlz77/source/ $(@D)
HOST_HLZ77_EXTRACT_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/hlz77/source/ $(@D)

define HOST_HLZ77_INSTALL_TOOLS
	mkdir -p ${TOPDIR}/build/tools/hlz77 && \
	$(INSTALL) -m 0755 -D ${HOST_DIR}/usr/bin/hlz77 $(TOPDIR)/build/tools/hlz77/hlz77 && \
	$(INSTALL) -m 0755 -D ${HOST_DIR}/usr/bin/png_transcode $(TOPDIR)/build/tools/hlz77/png_transcode
endef
HOST_HLZ77_POST_INSTALL_HOOKS += HOST_HLZ77_INSTALL_TOOLS

$(eval $(host-cmake-package))
