################################################################################
#
# libpng
#
################################################################################

LIBHPNG_VERSION = 1.6.37
LIBHPNG_SERIES = 16
LIBHPNG_SOURCE = libpng-$(LIBHPNG_VERSION).tar.xz
LIBHPNG_SITE = http://downloads.sourceforge.net/project/libpng/libpng$(LIBHPNG_SERIES)/$(LIBHPNG_VERSION)
LIBHPNG_LICENSE = Libpng-2.0
LIBHPNG_LICENSE_FILES = LICENSE
LIBHPNG_CPE_ID_VENDOR = libpng
LIBHPNG_INSTALL_STAGING = YES
LIBHPNG_DEPENDENCIES = hzlib
HOST_LIBHPNG_DEPENDENCIES = host-hzlib
LIBHPNG_CONFIG_SCRIPTS = libpng$(LIBHPNG_SERIES)-config libpng-config

ifeq ($(BR2_ARM_CPU_HAS_NEON)$(BR2_aarch64),y)
LIBHPNG_CONF_OPTS += --enable-arm-neon
else
LIBHPNG_CONF_OPTS += --disable-arm-neon
endif

ifeq ($(BR2_X86_CPU_HAS_SSE2),y)
LIBHPNG_CONF_OPTS += --enable-intel-sse
else
LIBHPNG_CONF_OPTS += --disable-intel-sse
endif

LIBHPNG_CONF_OPTS += --disable-shared --enable-static
HOST_LIBHPNG_CONF_OPTS += --disable-shared --enable-static

#HOST_CFLAGS += "-I$(HOST_DIR)/include"
#HOST_LDFLAGS += "-L$(HOST_DIR)/lib"

$(eval $(autotools-package))
$(eval $(host-autotools-package))
