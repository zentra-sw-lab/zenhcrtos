################################################################################
#
# libmupdf
#
################################################################################

LIBMUPDF_VERSION = 1.27.2
LIBMUPDF_SITE = https://github.com/ArtifexSoftware/mupdf.git
LIBMUPDF_SITE_METHOD = git

LIBMUPDF_EXTRACT_CMDS = \
	git -C $(@D) init && \
	git -C $(@D) remote add origin $(LIBMUPDF_SITE) && \
	git -C $(@D) fetch && \
	git -C $(@D) checkout master && \
	git -C $(@D) checkout $(LIBMUPDF_VERSION) && \
	git -C $(@D) submodule update --init --recursive

LIBMUPDF_INSTALL_STAGING = YES
LIBMUPDF_DEPENDENCIES = kernel pthread zlib
LIBMUPDF_LICENSE = AGPL-3.0-or-later
LIBMUPDF_LICENSE_FILES = COPYING

LIBMUPDF_BUILD_MODE = $(if $(BR2_ENABLE_DEBUG),debug,release)
LIBMUPDF_TARGET_CFLAGS = $(filter-out -I$(STAGING_DIR)/usr/include/freetype2,$(TARGET_CFLAGS))
LIBMUPDF_FEATURE_CFLAGS =
LIBMUPDF_HTML_ENGINE = n

ifneq ($(BR2_PACKAGE_LIBMUPDF_ENABLE_HTML),y)
LIBMUPDF_FEATURE_CFLAGS += -DFZ_ENABLE_HTML=0
else
LIBMUPDF_HTML_ENGINE = y
endif

ifneq ($(BR2_PACKAGE_LIBMUPDF_ENABLE_TXT),y)
LIBMUPDF_FEATURE_CFLAGS += -DFZ_ENABLE_TXT=0
else
LIBMUPDF_HTML_ENGINE = y
endif

ifneq ($(BR2_PACKAGE_LIBMUPDF_ENABLE_EPUB),y)
LIBMUPDF_FEATURE_CFLAGS += -DFZ_ENABLE_EPUB=0
else
LIBMUPDF_HTML_ENGINE = y
endif

ifneq ($(BR2_PACKAGE_LIBMUPDF_ENABLE_MOBI),y)
LIBMUPDF_FEATURE_CFLAGS += -DFZ_ENABLE_MOBI=0
else
LIBMUPDF_HTML_ENGINE = y
endif

ifneq ($(BR2_PACKAGE_LIBMUPDF_ENABLE_PDF),y)
LIBMUPDF_FEATURE_CFLAGS += -DFZ_ENABLE_PDF=0
endif

ifeq ($(LIBMUPDF_HTML_ENGINE),n)
LIBMUPDF_FEATURE_CFLAGS += \
	-DFZ_ENABLE_HTML_ENGINE=0 \
	-DFZ_ENABLE_FB2=0 \
	-DFZ_ENABLE_OFFICE=0
endif

ifeq ($(BR2_PACKAGE_LIBMUPDF_TRIM_CJK_FONTS),y)
LIBMUPDF_FEATURE_CFLAGS += -DTOFU_CJK
endif

ifeq ($(BR2_PACKAGE_LIBMUPDF_TRIM_NOTO_FONTS),y)
LIBMUPDF_FEATURE_CFLAGS += -DTOFU_NOTO
endif

ifeq ($(BR2_PACKAGE_LIBMUPDF_TRIM_SIL_FONTS),y)
LIBMUPDF_FEATURE_CFLAGS += -DTOFU_SIL
endif

ifeq ($(BR2_PACKAGE_LIBMUPDF_DISABLE_HYPHENATION),y)
LIBMUPDF_FEATURE_CFLAGS += -DFZ_ENABLE_HYPHEN=0
endif

LIBMUPDF_MAKE_FLAGS += \
	CC="$(TARGET_CC)" \
	CXX="$(TARGET_CXX)" \
	AR="$(TARGET_AR)" \
	LD="$(TARGET_LD)" \
	RANLIB="$(TARGET_RANLIB)" \
	build=$(LIBMUPDF_BUILD_MODE) \
	shared=no \
	threading=yes \
	USE_SYSTEM_LIBS=no \
	USE_SYSTEM_ZLIB=yes \
	SYS_ZLIB_CFLAGS="-I$(STAGING_DIR)/usr/include" \
	SYS_ZLIB_LIBS="-lz" \
	HAVE_X11=no \
	HAVE_GLUT=no \
	HAVE_LIBCRYPTO=no \
	HAVE_OBJCOPY=no \
	prefix=/usr \
	libdir=/usr/lib \
	incdir=/usr/include \
	XCFLAGS="$(LIBMUPDF_TARGET_CFLAGS) -I$(@D)/include -I$(STAGING_DIR)/usr/include -DFZ_ENABLE_ICC=0 -DFZ_ENABLE_BROTLI=0 -DFZ_ENABLE_OCR_OUTPUT=0 -DFZ_ENABLE_BARCODE=0 -DFZ_ENABLE_DOCX_OUTPUT=0 -DFZ_ENABLE_ODT_OUTPUT=0 $(LIBMUPDF_FEATURE_CFLAGS)" \
	XLDFLAGS="$(TARGET_LDFLAGS)" \
	XLIBS="-lm"

ifeq ($(LIBMUPDF_HTML_ENGINE),y)
LIBMUPDF_MAKE_FLAGS += html=yes
else
LIBMUPDF_MAKE_FLAGS += html=no
endif

ifeq ($(BR2_PACKAGE_LIBMUPDF_ENABLE_XPS),y)
LIBMUPDF_MAKE_FLAGS += xps=yes
else
LIBMUPDF_MAKE_FLAGS += xps=no
endif

ifeq ($(BR2_PACKAGE_LIBMUPDF_ENABLE_SVG),y)
LIBMUPDF_MAKE_FLAGS += svg=yes
else
LIBMUPDF_MAKE_FLAGS += svg=no
endif

ifeq ($(BR2_PACKAGE_LIBMUPDF_ENABLE_JS),y)
LIBMUPDF_MAKE_FLAGS += mujs=yes
else
LIBMUPDF_MAKE_FLAGS += mujs=no
endif

LIBMUPDF_MAKE_FLAGS += \
	tesseract=no \
	barcode=no \
	archive=no \
	extract=no

define LIBMUPDF_CHECK_THIRDPARTY
	test -f $(@D)/thirdparty/libjpeg/jpeglib.h || { \
		echo "libmupdf: missing MuPDF thirdparty sources: thirdparty/libjpeg"; \
		echo "libmupdf: missing vendored deps prevent RTOS integration."; \
		echo "libmupdf: see components/hclib/libmupdf/INTEGRATION.md"; \
		exit 1; \
	}
	test -f $(@D)/thirdparty/jbig2dec/jbig2.h || { \
		echo "libmupdf: missing MuPDF thirdparty sources: thirdparty/jbig2dec"; \
		echo "libmupdf: see components/hclib/libmupdf/INTEGRATION.md"; \
		exit 1; \
	}
	test -f $(@D)/thirdparty/freetype/include/ft2build.h || { \
		echo "libmupdf: missing MuPDF thirdparty sources: thirdparty/freetype"; \
		echo "libmupdf: see components/hclib/libmupdf/INTEGRATION.md"; \
		exit 1; \
	}
	if [ "$(LIBMUPDF_HTML_ENGINE)" = "y" ]; then \
		test -f $(@D)/thirdparty/gumbo-parser/src/gumbo.h || { \
			echo "libmupdf: missing MuPDF thirdparty sources: thirdparty/gumbo-parser"; \
			echo "libmupdf: html/txt/epub/mobi require gumbo."; \
			exit 1; \
		}; \
		test -f $(@D)/thirdparty/harfbuzz/src/hb.h || { \
			echo "libmupdf: missing MuPDF thirdparty sources: thirdparty/harfbuzz"; \
			echo "libmupdf: html/txt/epub/mobi require harfbuzz."; \
			exit 1; \
		}; \
	fi
endef

LIBMUPDF_PRE_CONFIGURE_HOOKS += LIBMUPDF_CHECK_THIRDPARTY

define LIBMUPDF_CONFIGURE_CMDS
endef

define LIBMUPDF_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(LIBMUPDF_MAKE_ENV) $(MAKE) $(LIBMUPDF_MAKE_FLAGS) -C $(@D) libs
endef

define LIBMUPDF_INSTALL_STAGING_CMDS
	$(TARGET_MAKE_ENV) $(LIBMUPDF_MAKE_ENV) $(MAKE) $(LIBMUPDF_MAKE_FLAGS) \
		DESTDIR=$(STAGING_DIR) -C $(@D) install-libs
endef

define LIBMUPDF_INSTALL_TARGET_CMDS
endef

define LIBMUPDF_CLEAN_CMDS
	$(TARGET_MAKE_ENV) $(LIBMUPDF_MAKE_ENV) $(MAKE) $(LIBMUPDF_MAKE_FLAGS) -C $(@D) clean
endef

$(eval $(generic-package))
