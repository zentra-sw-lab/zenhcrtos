################################################################################
#
# hbt
#
################################################################################

#HBT_DEBUG:=TRUE

ifdef HBT_DEBUG
HBT_SITE_METHOD = UNDEFINED
HBT_OVERRIDE_SRCDIR = $(TOPDIR)/components/hclib/hbt/source
else
HBT_VERSION = b23471cc3abe10832e132c494f56023ae6fb229f
HBT_SITE_METHOD = git
HBT_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/hbt.git
endif
HBT_INSTALL_STAGING = YES
HBT_DEPENDENCIES = kernel pthread
HBT_LICENSE = Apache-2.0
HBT_LICENSE_FILES = NOTICE

HBT_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(HBT_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(HBT_VERSION)

# CMake configuration options
HBT_CONF_OPTS = \
	-DCMAKE_BUILD_TYPE=$(if $(BR2_ENABLE_DEBUG),Debug,Release)

# Broadcom support
ifeq ($(BR2_PACKAGE_HBT_BCM),y)
HBT_CONF_OPTS += -DBOARD_HAVE_BLUETOOTH_BCM=ON
else
HBT_CONF_OPTS += -DBOARD_HAVE_BLUETOOTH_BCM=OFF
endif

# MCT transport
ifeq ($(BR2_PACKAGE_HBT_HCI_MCT),y)
HBT_CONF_OPTS += -DBLUETOOTH_HCI_USE_MCT=ON
else
HBT_CONF_OPTS += -DBLUETOOTH_HCI_USE_MCT=OFF
endif

# Vendor library support
ifeq ($(BR2_PACKAGE_HBT_VENDOR_RTK8723),y)
HBT_CONF_OPTS += -DBUILD_RTK8723_VENDOR=ON
else
HBT_CONF_OPTS += -DBUILD_RTK8723_VENDOR=OFF
endif

ifeq ($(BR2_PACKAGE_HBT_VENDOR_RTK8733BU),y)
HBT_CONF_OPTS += -DBUILD_RTK8733BU_VENDOR=ON
else
HBT_CONF_OPTS += -DBUILD_RTK8733BU_VENDOR=OFF
endif

ifeq ($(BR2_PACKAGE_HBT_VENDOR_AP6210),y)
HBT_CONF_OPTS += -DBUILD_AP6210_VENDOR=ON
else
HBT_CONF_OPTS += -DBUILD_AP6210_VENDOR=OFF
endif

ifeq ($(BR2_PACKAGE_HBT_VENDOR_MTK6622),y)
HBT_CONF_OPTS += -DBUILD_MTK6622_VENDOR=ON
else
HBT_CONF_OPTS += -DBUILD_MTK6622_VENDOR=OFF
endif

ifeq ($(BR2_PACKAGE_HBT_VENDOR_AIC8800D),y)
HBT_CONF_OPTS += -DBUILD_AIC8800D_VENDOR=ON
else
HBT_CONF_OPTS += -DBUILD_AIC8800D_VENDOR=OFF
endif

ifeq ($(BR2_PACKAGE_HBT_TEST),y)
HBT_CONF_OPTS += -DHBT_BUILD_TESTS=ON
endif

HBT_CONF_OPTS += -DHBT_LINUX_NATIVE=ON
HBT_CONF_OPTS += -DHBT_TARGET_RTOS=ON

# Control shared library build:
# - In RTOS: always disable (RTOS doesn't support shared libraries and PIC code)
# - In Linux buildroot: follow BR2_STATIC_LIBS setting
#   If BR2_STATIC_LIBS=y, disable shared library
#   Otherwise, enable shared library (default for Linux buildroot)
#
# Note: RTOS environment is detected by the build system automatically.
# When BR2_STATIC_LIBS is set, it means we should build static libraries only.
ifeq ($(BR2_STATIC_LIBS),y)
HBT_CONF_OPTS += -DHBT_BUILD_SHARED=OFF
else
# For Linux buildroot: enable shared library by default
# This allows Linux buildroot to build both static and shared libraries
HBT_CONF_OPTS += -DHBT_BUILD_SHARED=ON
endif

# Strip debug at install time (same as rtl8733bu): build leaves .a untouched;
# install runs strip_debug.sh then touch so make install does not rebuild .a.
define HBT_STRIP_BUILT_LIBS
	@if [ ! -f "$(TOPDIR)/components/prebuilts2026/strip_debug.sh" ]; then \
		echo "missing $(TOPDIR)/components/prebuilts2026/strip_debug.sh"; exit 1; \
	fi; \
	cp -f "$(TOPDIR)/components/prebuilts2026/strip_debug.sh" "$(@D)/strip_debug.sh"; \
	strip_args=""; \
	for lib in \
		"$(@D)/cmake/libhbt_static.a" \
		"$(@D)/vendor_libs/aic/libaic_vendor.a" \
		"$(@D)/vendor_libs/rtk/librtk_vendor.a"; do \
		if [ -f "$$lib" ]; then \
			strip_args="$$strip_args $$lib"; \
		fi; \
	done; \
	if [ -n "$$strip_args" ]; then \
		cd "$(@D)" && bash ./strip_debug.sh $$strip_args; \
		for lib in $$strip_args; do touch "$$lib"; done; \
	fi; \
	rm -f "$(@D)/strip_debug.sh" "$(@D)/.strip_debug_state"
endef

define HBT_INSTALL_STAGING_CMDS
	$(call HBT_STRIP_BUILT_LIBS)
	$(TARGET_MAKE_ENV) $(HBT_MAKE_ENV) $(HBT_MAKE) $(HBT_MAKE_OPTS) $(HBT_INSTALL_STAGING_OPTS) -C $(@D)
	$(INSTALL) -d -m 0755 $(STAGING_DIR)/usr/include
	cp -r $(@D)/app_api/include/hbt $(STAGING_DIR)/usr/include/
	find $(STAGING_DIR)/usr/include/hbt -type f -exec chmod 0644 {} \;
	find $(STAGING_DIR)/usr/include/hbt -type d -exec chmod 0755 {} \;
endef

define HBT_INSTALL_TARGET_CMDS
	$(call HBT_STRIP_BUILT_LIBS)
	$(INSTALL) -d -m 0755 $(PREBUILT_ARCH_DIR)/usr/lib $(PREBUILT_ARCH_DIR)/usr/include
	cp -f $(@D)/cmake/libhbt_static.a $(PREBUILT_ARCH_DIR)/usr/lib/
	if [ -f $(@D)/vendor_libs/aic/libaic_vendor.a ]; then \
		cp -f $(@D)/vendor_libs/aic/libaic_vendor.a $(PREBUILT_ARCH_DIR)/usr/lib/; \
	fi
	if [ -f $(@D)/vendor_libs/rtk/librtk_vendor.a ]; then \
		cp -f $(@D)/vendor_libs/rtk/librtk_vendor.a $(PREBUILT_ARCH_DIR)/usr/lib/; \
	fi
	cp -r $(@D)/app_api/include/hbt $(PREBUILT_ARCH_DIR)/usr/include/
	find $(PREBUILT_ARCH_DIR)/usr/include/hbt -type f -exec chmod 0644 {} \;
	find $(PREBUILT_ARCH_DIR)/usr/include/hbt -type d -exec chmod 0755 {} \;
endef

$(eval $(cmake-package))
