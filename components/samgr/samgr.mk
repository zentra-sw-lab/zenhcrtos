################################################################################
#
# SAMGR System Ability Manager
#
################################################################################

SAMGR_VERSION =
SAMGR_SITE_METHOD = UNDEFINED
SAMGR_SITE = UNDEFINED
SAMGR_LICENSE = LGPL-2.0+
SAMGR_LICENSE_FILES = COPYING
SAMGR_INSTALL_STAGING = YES

SAMGR_BUILD_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/samgr/source/ $(@D)
SAMGR_EXTRACT_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/samgr/source/ $(@D)

SAMGR_DEPENDENCIES += kernel pthread
SAMGR_CONF_OPTS += -DHCRTOS=ON

ifeq ($(BR2_PACKAGE_SAMGR_RPC_USB),y)
SAMGR_CONF_OPTS += -DSAMGR_RPC_USB=ON
SAMGR_CONF_OPTS += -DSAMGR_RPC_USBPORT=$(BR2_PACKAGE_SAMGR_RPC_USBPORT)
endif

ifeq ($(BR2_PACKAGE_SAMGR_RPC_SOCKET),y)
SAMGR_CONF_OPTS += -DSAMGR_RPC_SOCKET=ON
SAMGR_CONF_OPTS += -DSAMGR_RPC_SOCKET_PORT=$(BR2_PACKAGE_SAMGR_RPC_SOCKET_PORT)
endif

ifeq ($(BR2_PACKAGE_SAMGR_RPC_UART),y)
SAMGR_CONF_OPTS += -DSAMGR_RPC_UART=ON
SAMGR_CONF_OPTS += -DSAMGR_RPC_UART_DEVICE=$(call qstrip,$(BR2_PACKAGE_SAMGR_RPC_UART_DEVICE))
endif

SAMGR_CONF_OPTS += -DSAMGR_LOG_COMPILE_LEVEL=$(BR2_PACKAGE_SAMGR_LOG_LEVEL)

define SAMGR_INSTALL_TO_VSCODE
	$(Q)( \
	if test -d $(TOPDIR)/components/lv_port_pc_vscode/source; then \
		mkdir -p $(TOPDIR)/components/lv_port_pc_vscode/source/include/samgr && \
		cp -rf $(@D)/interfaces/kits/samgr/*.h $(TOPDIR)/components/lv_port_pc_vscode/source/include/samgr/; \
		cp -rf $(@D)/interfaces/kits/communication/broadcast/*.h $(TOPDIR)/components/lv_port_pc_vscode/source/include/samgr/; \
		cp -rf $(@D)/utils_lite/include/*.h $(TOPDIR)/components/lv_port_pc_vscode/source/include/samgr/; \
		cp -rf $(@D)/samgr_rpc/*.h $(TOPDIR)/components/lv_port_pc_vscode/source/include/samgr/; \
	fi; \
	)
endef

SAMGR_POST_INSTALL_TARGET_HOOKS += SAMGR_INSTALL_TO_VSCODE

$(eval $(cmake-package))
