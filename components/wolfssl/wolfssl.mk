################################################################################
#
# wolfssl
#
################################################################################

WOLFSSL_VERSION = 5.6.2-stable
WOLFSSL_SOURCE = v$(WOLFSSL_VERSION).tar.gz
WOLFSSL_SITE = https://github.com/wolfSSL/wolfssl/archive/refs/tags
WOLFSSL_INSTALL_STAGING = YES

WOLFSSL_LICENSE = GPL-2.0+
WOLFSSL_LICENSE_FILES = COPYING LICENSING
WOLFSSL_CPE_ID_VENDOR = wolfssl

WOLFSSL_DEPENDENCIES += kernel newlib pthread

# wolfssl's source code is released without a configure
# script, so we need autoreconf
WOLFSSL_AUTORECONF = YES

WOLFSSL_FASTMATH_MAX_BITS = 8192
WOLFSSL_FASTMATH_FLAGS = -DFP_MAX_BITS=$(WOLFSSL_FASTMATH_MAX_BITS)
# Keep per-connection 16KB static TLS input/output buffers. Without this
# wolfSSL falls back to a 128B static buffer and does a 16KB malloc + ForceZero
# + free for EVERY application-data record (~460/s at 100Mbps), wasting CPU
# and churning the RTOS heap. Cost: ~33KB per active WOLFSSL connection.
# NOTE: use LARGE_STATIC_BUFFERS, not -DRECORD_SIZE: in 5.6.2 MAX_RECORD_SIZE
# is an enum (invisible to the preprocessor), so the "#if RECORD_SIZE >
# MAX_RECORD_SIZE" guard in internal.h rejects any -DRECORD_SIZE value.
WOLFSSL_RECORD_FLAGS = -DLARGE_STATIC_BUFFERS

WOLFSSL_CONF_OPTS = --disable-examples --disable-crypttests
WOLFSSL_CONF_OPTS += --disable-shared --enable-static
WOLFSSL_CONF_OPTS += --enable-fastmath
WOLFSSL_CONF_OPTS += --disable-singlethreaded
WOLFSSL_CONF_OPTS += --enable-ffmpeg
WOLFSSL_CONF_OPTS += --enable-opensslall
WOLFSSL_CONF_OPTS += --enable-opensslextra
WOLFSSL_CONF_OPTS += --enable-aescbc
WOLFSSL_CONF_OPTS += --enable-aesccm
WOLFSSL_CONF_OPTS += --enable-aesctr
WOLFSSL_CONF_OPTS += --enable-aesofb
WOLFSSL_CONF_OPTS += --enable-aescfb
WOLFSSL_CONF_OPTS += --enable-oldtls
WOLFSSL_CONF_OPTS += --enable-tlsv10
WOLFSSL_CONF_OPTS += --enable-ocsp
WOLFSSL_CONF_OPTS += --enable-ocspstapling
WOLFSSL_CONF_OPTS += --enable-ocspstapling2
WOLFSSL_CONF_OPTS += --enable-certgen
WOLFSSL_CONF_OPTS += --enable-certreq
WOLFSSL_CONF_OPTS += --enable-keygen
WOLFSSL_CONF_OPTS += --enable-sha224
WOLFSSL_CONF_OPTS += --disable-errorqueue
WOLFSSL_CONF_OPTS += --disable-error-queue-per-thread
WOLFSSL_CONF_OPTS += --enable-sni
WOLFSSL_CONF_OPTS += --enable-alpn
WOLFSSL_CONF_OPTS += --disable-chacha
WOLFSSL_CONF_OPTS += --disable-poly1305
WOLFSSL_CONF_OPTS += --disable-tls13
WOLFSSL_CONF_OPTS += --enable-des3
WOLFSSL_CONF_OPTS += --enable-curl
WOLFSSL_CONF_OPTS += --enable-bind
WOLFSSL_CONF_OPTS += --enable-smallstack
WOLFSSL_CONF_OPTS += --enable-aesgcm-stream
WOLFSSL_CONF_OPTS += --enable-curve25519
WOLFSSL_CONF_OPTS += --enable-ed25519

ifeq ($(BR2_PACKAGE_PREBUILTS_WPA_SUPPLICANT_NL_V210),y)
WOLFSSL_CONF_OPTS += --enable-cmac
WOLFSSL_CONF_OPTS += --enable-md4
WOLFSSL_CONF_OPTS += --enable-aeskeywrap
WOLFSSL_CONF_OPTS += --enable-opensslall
WOLFSSL_CONF_OPTS += --enable-opensslextra
#WOLFSSL_CONF_OPTS += --enable-wpas
endif

ifeq ($(BR2_PACKAGE_PREBUILTS_WPA_SUPPLICANT_NL_V210),y)
WOLFSSL_CONF_ENV += CPPFLAGS="$(TARGET_CPPFLAGS) -DWOLFSSL_HCOS -DHC_RTOS -DHAVE_EX_DATA -DOPENSSL_EXTRA -DWOLFSSL_DER_LOAD -DWOLFSSL_CERT_EXT $(WOLFSSL_FASTMATH_FLAGS) $(WOLFSSL_RECORD_FLAGS)"
WOLFSSL_CONF_ENV += CFLAGS="$(TARGET_CFLAGS) -DWOLFSSL_HCOS -DHC_RTOS -DHAVE_EX_DATA -DOPENSSL_EXTRA -DWOLFSSL_DER_LOAD -DWOLFSSL_CERT_EXT $(WOLFSSL_FASTMATH_FLAGS) $(WOLFSSL_RECORD_FLAGS)"
else
WOLFSSL_CONF_ENV += CPPFLAGS="$(TARGET_CPPFLAGS) -DWOLFSSL_HCOS -DHC_RTOS $(WOLFSSL_FASTMATH_FLAGS) $(WOLFSSL_RECORD_FLAGS)"
WOLFSSL_CONF_ENV += CFLAGS="$(TARGET_CFLAGS) -DWOLFSSL_HCOS -DHC_RTOS $(WOLFSSL_FASTMATH_FLAGS) $(WOLFSSL_RECORD_FLAGS)"
endif

define WOLFSSL_CONFIGURE_CMDS
	(cd $(@D) && rm -rf config.cache && \
	$(TARGET_CONFIGURE_OPTS) \
	$(TARGET_CONFIGURE_ARGS) \
	$(WOLFSSL_CONF_ENV) \
	./configure \
		--target=mips-mti-elf \
		--host=mips-mti-elf \
		--build=x86_64 \
		--prefix=/usr \
		$(SHARED_STATIC_LIBS_OPTS) \
		$(WOLFSSL_CONF_OPTS) \
	)
endef

define WOLFSSL_CREATE_OPENSSL_LINK
	if test -d $(STAGING_DIR)/usr/include/openssl; then \
		echo "openssl exist"; \
	else \
		ln -s $(STAGING_DIR)/usr/include/wolfssl/openssl $(STAGING_DIR)/usr/include/; \
	fi;
endef

define WOLFSSL_SED_SETTINGS_HEADER
	sed -i 's/#ifdef EXTERNAL_OPTS_OPENVPN/#if 1/g' $(STAGING_DIR)/usr/include/wolfssl/wolfcrypt/settings.h
endef

define WOLFSSL_FORCE_FASTMATH_MAX_BITS
	if test -f $(STAGING_DIR)/usr/include/wolfssl/options.h; then \
		awk -v bits="$(WOLFSSL_FASTMATH_MAX_BITS)" ' \
			/#undef  FP_MAX_BITS/ || /#define FP_MAX_BITS/ { next } \
			{ print } \
			/^#define USE_FAST_MATH$$/ { \
				print ""; \
				print "#undef  FP_MAX_BITS"; \
				print "#define FP_MAX_BITS " bits; \
			} \
		' $(STAGING_DIR)/usr/include/wolfssl/options.h > $(STAGING_DIR)/usr/include/wolfssl/options.h.tmp && \
		mv $(STAGING_DIR)/usr/include/wolfssl/options.h.tmp $(STAGING_DIR)/usr/include/wolfssl/options.h; \
	fi
endef

WOLFSSL_POST_INSTALL_TARGET_HOOKS += WOLFSSL_CREATE_OPENSSL_LINK WOLFSSL_SED_SETTINGS_HEADER WOLFSSL_FORCE_FASTMATH_MAX_BITS

$(eval $(autotools-package))
