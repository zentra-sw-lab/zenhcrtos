################################################################################
#
# swt6621s
#
################################################################################
SWT6621S_VERSION = e0477dd06e2fa1e40514c97e419ac1690aa90825
SWT6621S_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/swt6621s.git
SWT6621S_DEPENDENCIES = kernel
SWT6621S_SITE_METHOD = git

SWT6621S_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="${TARGET_LDFLAGS}"
		

SWT6621S_INSTALL_STAGING = YES

# 每次解压/打补丁后强制关闭 bringup 调试日志（避免仅改 output 目录却被 dirclean 冲掉）
define SWT6621S_REDUCE_DEBUG_LOGS
	$(Q)if [ -f "$(@D)/seekwaveplatform_lite/usb/skw_usb_io.c" ]; then \
		$(SED) -i 's/^#define skw_probe_dbg.*/#define skw_probe_dbg(fmt, ...) do { } while (0)/' \
			"$(@D)/seekwaveplatform_lite/usb/skw_usb_io.c" 2>/dev/null || true; \
		$(SED) -i 's/^#if SKW_PROBE_DBG$$/#if 0/' \
			"$(@D)/seekwaveplatform_lite/usb/skw_usb_io.c" 2>/dev/null || true; \
	fi
	$(Q)if [ -f "$(@D)/seekwaveplatform_lite/Makefile" ]; then \
		grep -q 'SKW_PROBE_DBG=0' "$(@D)/seekwaveplatform_lite/Makefile" || \
		$(SED) -i '/CONFIG_SKW_PLATFORM_LITE/a ccflags-y += -DSKW_PROBE_DBG=0' \
			"$(@D)/seekwaveplatform_lite/Makefile" 2>/dev/null || true; \
	fi
	$(Q)if [ -f "$(@D)/swt6621s_wifi/skw_rx.c" ]; then \
		$(SED) -i '/skw_warn("port: /d;/skw_dbg("port: /d;/skw_warn("skb info: /d;/skw_dbg("skb info: /d;/skw_warn("adma skb info: /d;/skw_dbg("adma skb info: /d' \
			"$(@D)/swt6621s_wifi/skw_rx.c" 2>/dev/null || true; \
	fi
	$(Q)if [ -f "$(@D)/swt6621s_wifi/skw_log.c" ]; then \
		$(SED) -i 's/skw_set_log_level(SKW_WARN)/skw_set_log_level(SKW_LOG_LEVEL)/' \
			"$(@D)/swt6621s_wifi/skw_log.c" 2>/dev/null || true; \
	fi
endef
SWT6621S_POST_PATCH_HOOKS += SWT6621S_REDUCE_DEBUG_LOGS

SWT6621S_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(SWT6621S_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(SWT6621S_VERSION)


SWT6621S_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(SWT6621S_MAKE_ENV) $(MAKE) $(SWT6621S_MAKE_FLAGS) -C $(@D) clean
SWT6621S_BUILD_CMDS = $(TARGET_MAKE_ENV) $(SWT6621S_MAKE_ENV) $(MAKE) $(SWT6621S_MAKE_FLAGS) -C $(@D) all
SWT6621S_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(SWT6621S_MAKE_ENV) $(MAKE) $(SWT6621S_MAKE_FLAGS) -C $(@D) install

$(eval $(generic-package))
