LIBLVGL_V9_MAKE_FLAGS += \
		TARGET_CROSS=$(TARGET_CROSS) \
		TARGET_CFLAGS="$(TARGET_CFLAGS)"
	
#CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"

LIBLVGL_V9_INSTALL_STAGING = YES

LIBLVGL_V9_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(LIBLVGL_V9_MAKE_ENV) $(MAKE) $(LIBLVGL_V9_MAKE_FLAGS) -f $(@D)/Makefile.rtos -C $(@D) clean
LIBLVGL_V9_BUILD_CMDS = rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude ./Makefile --exclude .hg --exclude .bzr \
		     --exclude CVS $(TOPDIR)/components/liblvgl-v9/source/ $(@D) && \
		     echo "silentoldconfig:">$(@D)/Makefile && \
		     if [ ! -f $(@D)/.config ];then \
		     cp $(BR2_PACKAGE_LIBLVGL_V9_CONFIG) $(@D)/.config; \
		     cp $(BR2_PACKAGE_LIBLVGL_V9_CONFIG) $(@D)/.config.old;\
		     $(@D)/scripts/merge_config.sh -m -O $(@D) $(@D)/.config;fi && \
		     if [ ! -f $(@D)/include/generated/autoconf.h -o $(@D)/.config -nt $(@D)/include/generated/autoconf.h ];then \
		     $(MAKE) -C $(@D) MENUCONFIG=y -f Makefile.rtos olddefconfig; \
		     $(MAKE) -C $(@D) MENUCONFIG=y -f Makefile.rtos silentoldconfig;fi && \
		     $(TARGET_MAKE_ENV) $(LIBLVGL_V9_MAKE_ENV) $(MAKE) $(LIBLVGL_V9_MAKE_FLAGS) -f $(@D)/Makefile.rtos -C $(@D) all

LIBLVGL_V9_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(LIBLVGL_V9_MAKE_ENV) $(MAKE) $(LIBLVGL_V9_MAKE_FLAGS) -f $(@D)/Makefile.rtos -C $(@D) install

LIBLVGL_V9_SUPPORT_SEPARATE_OUTPUT = YES

LIBLVGL_V9_DEPENDENCIES = kernel pthread
ifneq ($(BR2_PACKAGE_LIBGE),)
LIBLVGL_V9_DEPENDENCIES += libge
endif

$(eval $(generic-package))

liblvgl-v9-menuconfig:
	rsync -au --chmod=u=rwX,go=rX  --exclude .svn --exclude .git --exclude .hg --exclude .bzr --exclude CVS $(TOPDIR)/components/liblvgl-v9/source/ $(BUILD_DIR)/liblvgl-v9
	if [ ! -f $(BUILD_DIR)/liblvgl-v9/.config ];then \
		cp $(BR2_PACKAGE_LIBLVGL_V9_CONFIG) $(BUILD_DIR)/liblvgl-v9/.config; \
		cp $(BR2_PACKAGE_LIBLVGL_V9_CONFIG) $(BUILD_DIR)/liblvgl-v9/.config.old;fi
	$(MAKE) menuconfig -C $(BUILD_DIR)/liblvgl-v9 MENUCONFIG=y -f Makefile.rtos

