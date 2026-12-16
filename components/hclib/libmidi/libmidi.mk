################################################################################
#
# libmidi
#
################################################################################

LIBMIDI_VERSION = e0955fe2493928e7bfe5942bb5de815dc5ba6c50
LIBMIDI_SITE_METHOD = git
LIBMIDI_SITE = ssh://git@hichiptech.gitlab.com:33888/hclib/libmidi.git

LIBMIDI_MAKE_FLAGS += \
		CROSS_COMPILE=$(TARGET_CROSS) \
		CFLAGS="$(TARGET_CFLAGS) -Wno-sign-compare -Wno-format-security -Wno-format-nonliteral" \
		LDFLAGS="${TARGET_LDFLAGS}"

LIBMIDI_INSTALL_STAGING = YES
#LIBMIDI_SUPPORT_SEPARATE_OUTPUT = YES
LIBMIDI_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LIBMIDI_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LIBMIDI_VERSION)


LIBMIDI_CLEAN_CMDS = $(TARGET_MAKE_ENV) $(LIBMIDI_MAKE_ENV) $(MAKE) $(LIBMIDI_MAKE_FLAGS) -C $(@D) clean
LIBMIDI_BUILD_CMDS = $(TARGET_MAKE_ENV) $(LIBMIDI_MAKE_ENV) $(MAKE) $(LIBMIDI_MAKE_FLAGS) -C $(@D) all
LIBMIDI_INSTALL_STAGING_CMDS = $(TARGET_MAKE_ENV) $(LIBMIDI_MAKE_ENV) $(MAKE) $(LIBMIDI_MAKE_FLAGS) -C $(@D) install

$(eval $(generic-package))
