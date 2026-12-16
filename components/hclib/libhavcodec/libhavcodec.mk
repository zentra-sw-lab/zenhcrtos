################################################################################
#
# libhavcodec
#
################################################################################

LIBHAVCODEC_VERSION = 464540d
LIBHAVCODEC_SITE_METHOD = git
LIBHAVCODEC_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libhavcodec.git
LIBHAVCODEC_DEPENDENCIES = kernel

LIBHAVCODEC_INSTALL_STAGING = YES
LIBHAVCODEC_LICENSE = LGPL-2.1+
LIBHAVCODEC_LICENSE_FILES = README.md

# Build options
LIBHAVCODEC_MAKE_ENV = \
	CC="$(TARGET_CC)" \
	AR="$(TARGET_AR)" \
	CFLAGS="$(TARGET_CFLAGS)"

# Fetch specific ref (branch/tag/commit). Skip git when source already present (e.g. local sync).
LIBHAVCODEC_EXTRACT_CMDS = \
	if [ -f $(@D)/common/Makefile ]; then exit 0; fi; \
	git -C $(@D) init && \
	(git -C $(@D) remote add origin $(LIBHAVCODEC_SITE) || true) && \
	git -C $(@D) fetch origin && \
	git -C $(@D) checkout $(LIBHAVCODEC_VERSION)

# Subdirectories to build
LIBHAVCODEC_SUBDIRS-y =
LIBHAVCODEC_SUBDIRS-y += common
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_AC3) += codecs/ac3
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_EAC3) += codecs/eac3
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_AAC) += codecs/aac
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_APE) += codecs/ape
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_FLAC) += codecs/flac
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_ADPCM) += codecs/adpcm
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_ALAC) += codecs/alac
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_G729) += codecs/g729
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_GSM) += codecs/gsm
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_MP3) += codecs/mp3
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_PCM) += codecs/pcm
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_SIPR) += codecs/sipr
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_RA_144) += codecs/ra_144
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_RA_288) += codecs/ra_288
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_MACE) += codecs/mace
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_TTA) += codecs/tta
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_RALF) += codecs/ralf
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_TAK) += codecs/tak
LIBHAVCODEC_SUBDIRS-$(BR2_PACKAGE_LIBHAVCODEC_SPEEX) += codecs/speex

# Speex codec depends on libspeex
ifeq ($(BR2_PACKAGE_LIBHAVCODEC_SPEEX),y)
LIBHAVCODEC_DEPENDENCIES += speex
endif

# Build target
define LIBHAVCODEC_BUILD_CMDS
	@echo "Building libhavcodec..."
	$(foreach subdir,$(LIBHAVCODEC_SUBDIRS-y), \
		$(LIBHAVCODEC_MAKE_ENV) $(MAKE) -C $(@D)/$(subdir) clean PREBUILT_DIR="$(PREBUILT_ARCH_DIR)" CC="$(TARGET_CC)" AR="$(TARGET_AR)" || true; \
		$(LIBHAVCODEC_MAKE_ENV) $(MAKE) -C $(@D)/$(subdir) PREBUILT_DIR="$(PREBUILT_ARCH_DIR)" CC="$(TARGET_CC)" AR="$(TARGET_AR)" || exit 1;)
endef

# Install to staging directory
define LIBHAVCODEC_INSTALL_STAGING_CMDS
	@echo "Installing libhavcodec to staging..."
	$(foreach subdir,$(LIBHAVCODEC_SUBDIRS-y), \
		$(LIBHAVCODEC_MAKE_ENV) $(MAKE) -C $(@D)/$(subdir) install PREBUILT_DIR="$(PREBUILT_ARCH_DIR)" PREBUILT_ARCH_DIR="$(PREBUILT_ARCH_DIR)" PREBUILT_SOC_DIR="$(PREBUILT_BASE_DIR)" CC="$(TARGET_CC)" AR="$(TARGET_AR)" || exit 1;)
endef

# Install to target (if needed)
define LIBHAVCODEC_INSTALL_TARGET_CMDS
	@echo "Installing libhavcodec to target..."
	# Libraries are static, no need to install to target
endef

# Clean
define LIBHAVCODEC_CLEAN_CMDS
	@echo "Cleaning libhavcodec..."
	$(foreach subdir,$(LIBHAVCODEC_SUBDIRS-y), \
		$(MAKE) -C $(@D)/$(subdir) clean PREBUILT_DIR="$(PREBUILT_ARCH_DIR)" || true;)
endef

$(eval $(generic-package))
