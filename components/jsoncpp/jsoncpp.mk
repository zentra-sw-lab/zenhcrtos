################################################################################
#
# jsoncpp
#
################################################################################

JSONCPP_VERSION = 1.9.4
JSONCPP_SOURCE = jsoncpp-$(JSONCPP_VERSION).tar.gz
JSONCPP_SITE = $(call github,open-source-parsers,jsoncpp,$(JSONCPP_VERSION))
JSONCPP_LICENSE = Public Domain or MIT
JSONCPP_LICENSE_FILES = LICENSE
JSONCPP_INSTALL_STAGING = YES
JSONCPP_INSTALL_TARGET = NO
JSONCPP_CONF_OPTS += \
	-DCMAKE_CXX_STANDARD=11 \
	-DCMAKE_CXX_STANDARD_REQUIRED=ON \
	-DBUILD_OBJECT_LIBS=OFF \
	-DBUILD_STATIC_LIBS=ON \
	-DJSONCPP_WITH_TESTS=OFF \
	-DJSONCPP_WITH_POST_BUILD_UNITTEST=OFF \
	-DJSONCPP_WITH_CMAKE_PACKAGE=ON \
	-DJSONCPP_WITH_PKGCONFIG_SUPPORT=ON \
	-DJSONCPP_WITH_EXAMPLE=OFF

define JSONCPP_DISABLE_CMAKE_COMPILE_FEATURES
	$(SED) '/target_compile_features/d' $(@D)/src/lib_json/CMakeLists.txt
	$(SED) 's/std::snprintf/::snprintf/g' $(@D)/include/json/config.h
endef
JSONCPP_POST_PATCH_HOOKS += JSONCPP_DISABLE_CMAKE_COMPILE_FEATURES

$(eval $(cmake-package))
