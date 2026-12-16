cmake_minimum_required(VERSION 3.0.0)

if(NOT DEFINED MAIN_APP_NAME OR MAIN_APP_NAME STREQUAL "")
	set(MAIN_APP_NAME "hstudioapp-projector")
	message(STATUS "MAIN_APP_NAME was not set or was empty. Using default: ${MAIN_APP_NAME}")
else()
	message(STATUS "MAIN_APP_NAME is set to: ${MAIN_APP_NAME}")
endif()

project(${MAIN_APP_NAME})
add_compile_options(-g)

if(DEFINED ENV{AUTO_CONFIG})
	get_filename_component(AUTO_CONFIG_DIR $ENV{AUTO_CONFIG} DIRECTORY)

	include_directories(${AUTO_CONFIG_DIR})
	add_compile_options(-include $ENV{AUTO_CONFIG})

endif()

if (BR2_PACKAGE_PROJECTOR_LITE)
      set(UI_LIB_NAME hstudio-projector-lite)
  elseif (BR2_PACKAGE_PROJECTOR_SPLIT)
      set(UI_LIB_NAME hstudio-projector-split)
  elseif (BR2_PACKAGE_PROJECTOR_FLATTEN_FILELIST)
      set(UI_LIB_NAME hstudio-projector-flatten-filelist)
  elseif (BR2_PACKAGE_PROJECTOR_RAW_IMAGE)
      set(UI_LIB_NAME hstudio-projector-raw-image)
  else()
      set(UI_LIB_NAME hstudio-projector)
endif()

set(UI_LIB_PATH ${PROJECT_SOURCE_DIR}/${UI_LIB_NAME})

get_filename_component(SYSROOT_PATH "${CMAKE_SYSROOT}" ABSOLUTE)
include_directories(SYSTEM "${SYSROOT_PATH}/usr/include/lvgl")
include_directories(SYSTEM "${SYSROOT_PATH}/usr/include/lvgl/lvgl")

message(STATUS "SYSROOT_PATH = ${SYSROOT_PATH}")

include_directories(
	${UI_LIB_PATH}
	${PROJECT_SOURCE_DIR}/utils
	)

add_subdirectory(app)
link_directories(${UI_LIB_PATH})
link_directories(app)
add_definitions(-DCONFIG_LIB_CONSOLE)

file(GLOB SOURCES
	${PROJECT_SOURCE_DIR}/ui-input-keypad.c
	${PROJECT_SOURCE_DIR}/ui-input-pointer.c
	${PROJECT_SOURCE_DIR}/ui-input.c
	${PROJECT_SOURCE_DIR}/ui-main.c
	${PROJECT_SOURCE_DIR}/main.linux.c
	)
file(GLOB UTILS_SOURCES
	utils/actions_common.cpp
	utils/key_simu_test.c
	utils/app_exception.c
	)

#add_library(ui SHARED)
#target_link_libraries(ui PRIVATE ui-lnx app)
add_executable(${MAIN_APP_NAME} ${SOURCES} ${UTILS_SOURCES})

set(EXTRA_LIBS "")

if (BR2_PACKAGE_HCCAST2)
	list(APPEND EXTRA_LIBS hccast2-com)
endif ()

if (BR2_PACKAGE_HCCAST2_IPTV)
	list(APPEND EXTRA_LIBS hccast2-iptv)
endif ()

if (BR2_PACKAGE_HCCAST2_WIRELESS)
	list(APPEND EXTRA_LIBS hccast2-wl)
endif ()

if (BR2_PACKAGE_HCCAST2_NET)
	list(APPEND EXTRA_LIBS hccast2-net)
endif ()

if (BR2_PACKAGE_HCCAST2_HCAR)
	list(APPEND EXTRA_LIBS hccast2-hcar)
endif ()

if (BR2_PACKAGE_HCCAST2_MIRACAST)
	list(APPEND EXTRA_LIBS miracast)
endif ()

if (BR2_PACKAGE_HCCAST2_USBMIRROR)
	list(APPEND EXTRA_LIBS hccast2-um)
endif ()

if (BR2_PACKAGE_HCCAST2_DLNA)
	list(APPEND EXTRA_LIBS dlna)
endif ()

if (BR2_PACKAGE_HCCAST2_DIAL)
	list(APPEND EXTRA_LIBS dial)
endif ()

if (BR2_PACKAGE_LIBUSB)
	list(APPEND EXTRA_LIBS usb-1.0)
endif ()

if (BR2_PACKAGE_LIBOPENSSL)
	list(APPEND EXTRA_LIBS ssl crypto)
endif ()

if (BR2_PACKAGE_PREBUILTS_LIBMDNS)
	list(APPEND EXTRA_LIBS mdns)
endif ()

if (BR2_PACKAGE_CJSON)
	list(APPEND EXTRA_LIBS cjson)
endif ()

if (BR2_PACKAGE_WPA_SUPPLICANT)
	list(APPEND EXTRA_LIBS wpa_client)
endif ()

if (BR2_PACKAGE_LIBCURL)
	list(APPEND EXTRA_LIBS curl)
endif ()

if (BR2_PACKAGE_BLUETOOTH)
	list(APPEND EXTRA_LIBS bluetooth)
endif ()

if (BR2_PACKAGE_FFMPEG_SWSCALE)
	list(APPEND EXTRA_LIBS swscale)
endif ()

if (BR2_PACKAGE_PCRE)
	list(APPEND EXTRA_LIBS pcre)
endif ()

if (BR2_PACKAGE_LIBNL)
	list(APPEND EXTRA_LIBS nl-3 nl-genl-3 nl-route-3)
endif ()

if (BR2_PACKAGE_PREBUILTS_LIBHIDALGO)
	list(APPEND EXTRA_LIBS hidalgo)
endif ()

target_link_libraries(${MAIN_APP_NAME} PRIVATE pthread lvgl console samgr hudi spectrum ffplayer hcfota hsvc app ui-lnx stdc++)

if (EXTRA_LIBS)
	message(STATUS "EXTRA_LIBS:  ${EXTRA_LIBS}")
	target_link_libraries(${MAIN_APP_NAME} PRIVATE ${EXTRA_LIBS})
endif ()

install(TARGETS ${MAIN_APP_NAME} RUNTIME DESTINATION bin)
install(FILES ${UI_LIB_NAME}/libui-lnx.so DESTINATION lib)
install(TARGETS app LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
