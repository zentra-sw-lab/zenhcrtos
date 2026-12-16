cmake_minimum_required(VERSION 3.0.0)
project(hsvc)
add_compile_options(-g)

message(STATUS "Install Prefix (CMAKE_INSTALL_PREFIX):     ${CMAKE_INSTALL_PREFIX}")
message(STATUS "Binary Directory (BIN_INSTALL_DIR):        ${BIN_INSTALL_DIR}")
message(STATUS "Library Directory (LIB_INSTALL_DIR):       ${LIB_INSTALL_DIR}")
message(STATUS "Include Directory (INCLUDE_INSTALL_DIR):   ${INCLUDE_INSTALL_DIR}")
message(STATUS "Documentation Directory (DOC_INSTALL_DIR): ${DOC_INSTALL_DIR}")
message(STATUS "Man Pages Directory (MAN_INSTALL_DIR):     ${MAN_INSTALL_DIR}")
message(STATUS "Build Type (CMAKE_BUILD_TYPE):             ${CMAKE_BUILD_TYPE}")
message(STATUS "Build static libraries:                    ${BUILD_STATIC_LIBS}")
message(STATUS "Build shared library:                      ${BUILD_SHARED_LIBS}")
message(STATUS "Project source dir::                       ${PROJECT_SOURCE_DIR}")
message(STATUS "C++ Compiler Version:                      ${CMAKE_CXX_COMPILER_VERSION}")

if(HCRTOS)
set(LIB_TYPE STATIC)
else()
set(LIB_TYPE SHARED)
add_definitions(-DCONFIG_LIB_CONSOLE)
endif()

set(HSVC_BT_MAX_SAVED_DEVICE 3 CACHE STRING "Maximum number of saved bluetooth devices")
set(HSVC_NETMGR_MAX_SAVED_AP 5 CACHE STRING "Maximum number of saved AP")
set(HSVC_CAST_AIRP2P_CH 149 CACHE STRING "Airp2p discover ch")
set(HSVC_NETMGR_AP_MODE 1 CACHE STRING "AP MODE")
set(HSVC_NETMGR_AP_24G_CH 1 CACHE STRING "AP 2.4G channel")
set(HSVC_NETMGR_AP_5G_CH 36 CACHE STRING "AP 5G channel")
set(HSVC_LOG_LEVEL 3 CACHE STRING "Log Level")

add_definitions(-DHSVC_LOG_LEVEL=${HSVC_LOG_LEVEL})

configure_file(config.h.in ${PROJECT_BINARY_DIR}/include/config.h)

add_library(hsvc ${LIB_TYPE})

file(GLOB_RECURSE HEADERS
	"include/*h"
	"api/include/*hpp"
	"3rdparty/include/*h"
	"3rdparty/api/include/*hpp"
	"hsvcScene/include/*hpp"
	"hsvcScene/include/*h"
)
message(STATUS "HSVC_HEADERS: ${HEADERS}")
target_include_directories(hsvc PRIVATE
	./include
	./common
	./api/include
	./3rdparty/include
	./3rdparty/api/include
	./HdmiNetDisplay/runtime
	./hsvcScene/include
	${LIBUSB_INC}
)

if(SOC_HC15XX)
	add_definitions(-DSOC_HC15XX)
endif()

if(HSVC_COMM_GBK)
	add_definitions(-DCONFIG_HSVC_COMM_GBK)
endif()

file(GLOB COM_SRC
	common/log.c
	common/gbk2unicode.c
	common/display_inner.c
	common/upgrade_inner.c
	common/system.c
	common/hsvc_sys_prop_mgr_reload_stub.c
)
target_sources(hsvc PRIVATE ${COM_SRC})

if (HSVC_FMGR)
	file(GLOB FMGR_SRC
		FileMgr/fmgr.c
	)
	target_sources(hsvc PRIVATE ${FMGR_SRC})
endif()

if (HSVC_AV)
	file(GLOB AV_SRC
		AV/av.c
	)
	target_sources(hsvc PRIVATE ${AV_SRC})
	if (HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE)
		target_sources(hsvc PRIVATE
			AV/photo/hsvc_av_photo_effect.c
			AV/photo/hsvc_av_photo_player.c
			AV/photo/hsvc_av_photo_mmz.c
		)
		target_compile_definitions(hsvc PRIVATE HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE=1)
		if (HSVC_AV_ENABLE_PHOTO_PRELOAD)
			target_compile_definitions(hsvc PRIVATE HSVC_AV_ENABLE_PHOTO_PRELOAD=1)
		endif()
		if (HSVC_AV_PHOTO_SWITCH_EFFECT_ZOOM_PUSH)
			target_compile_definitions(hsvc PRIVATE HSVC_AV_PHOTO_SWITCH_EFFECT_ZOOM_PUSH=1)
		elseif (HSVC_AV_PHOTO_SWITCH_EFFECT_PUSH)
			target_compile_definitions(hsvc PRIVATE HSVC_AV_PHOTO_SWITCH_EFFECT_PUSH=1)
		endif()
	endif()
endif()

if (HSVC_PROPERTY)
	file(GLOB PROPERTY_SRC
		Property/property.c
	)
	target_sources(hsvc PRIVATE ${PROPERTY_SRC})
endif()

if (HSVC_AUDIOMGR)
	file(GLOB AUDIOMGR_SRC
		AudioMgr/audio_mgr.c
	)
	target_sources(hsvc PRIVATE ${AUDIOMGR_SRC})
endif()

if (HSVC_AUDIODEC)
	file(GLOB AUDIODEC_SRC
		AudioDec/hsvc_audiodec.c
	)
	target_sources(hsvc PRIVATE ${AUDIODEC_SRC})
endif()

if (HSVC_BT)
	file(GLOB BT_SRC
		BT/bt.c
	)
	target_sources(hsvc PRIVATE ${BT_SRC})

	if (HSVC_BT_AC6956CGX)
		add_definitions(-DCONFIG_HSVC_BT_AC6956CGX)
	endif()

	if (HSVC_BT_AC6955FGX)
		add_definitions(-DCONFIG_HSVC_BT_AC6955FGX)
	endif()

	if (HSVC_BT_AC632GX)
		add_definitions(-DCONFIG_HSVC_BT_AC632GX)
	endif()

	if (HSVC_BT_AB5301)
		add_definitions(-DCONFIG_HSVC_BT_AB5301)
	endif()

	if (HSVC_BT_AC695GX)
		add_definitions(-DCONFIG_HSVC_BT_AC695GX)
	endif()

	if(HSVC_BT_AC6951C)
		add_definitions(-DCONFIG_HSVC_BT_AC6951C)
	endif()

	if(HSVC_BT_AB5602)
		add_definitions(-DCONFIG_HSVC_BT_AB5602)
	endif()

	if(HSVC_BT_AC6966YY)
		add_definitions(-DCONFIG_HSVC_BT_AC6966YY)
	endif()

	if (HSVC_BT_AC6956FGX)
		add_definitions(-DCONFIG_HSVC_BT_AC6956FGX)
	endif()

	if (HSVC_BT_AC6966B)
		add_definitions(-DCONFIG_HSVC_BT_AC6966B)
	endif()

	if (HSVC_BT_HBT_USB)
		add_definitions(-DCONFIG_HSVC_BT_HBT_USB)
	endif()

endif()

if (HSVC_CAST)
	if (HSVC_CAST_AIR)
		target_sources(hsvc PRIVATE Cast/cast_air.c)
		add_definitions(-DCONFIG_HSVC_CAST_AIR)
	endif()

	if (HSVC_CAST_DLNA)
		target_sources(hsvc PRIVATE Cast/cast_dlna.c)
		target_sources(hsvc PRIVATE Cast/cast_qplay.c)
		add_definitions(-DCONFIG_HSVC_CAST_DLNA)
	endif()

	if (HSVC_CAST_USBMIRROR)
		target_sources(hsvc PRIVATE Cast/cast_um.c)
		add_definitions(-DCONFIG_HSVC_CAST_USBMIRROR)
		if (HSVC_CAST_UM_SLAVE)
			add_definitions(-DCONFIG_HSVC_CAST_UM_SLAVE)
			if (HSVC_CAST_UM_UAC_GADGET)
				add_definitions(-DCONFIG_HSVC_CAST_UM_UAC_GADGET)
			endif()
		endif()
	endif()

	if (HSVC_CAST_MIRACAST)
		target_sources(hsvc PRIVATE Cast/cast_mira.c)
		target_sources(hsvc PRIVATE Cast/cast_mira_uibc.c)
		add_definitions(-DCONFIG_HSVC_CAST_MIRACAST)
	endif()

	if (HSVC_CAST_PHOTO_DETECT)
		add_definitions(-DCONFIG_HSVC_CAST_PHOTO_DETECT)
	endif()

	if (HSVC_CAST_HCLINK)
		target_sources(hsvc PRIVATE Cast/cast_hclink.c)
		add_definitions(-DCONFIG_HSVC_CAST_HCLINK)
	endif()

	if (HSVC_CAST_DIAL)
		target_sources(hsvc PRIVATE Cast/cast_dial.c)
		add_definitions(-DCONFIG_HSVC_CAST_DIAL)
	endif()

	if (HSVC_CAST_ICAR)
		target_sources(hsvc PRIVATE Cast/cast_icar.c)
		target_sources(hsvc PRIVATE Cast/cast_icar_cp3959.c)
		target_sources(hsvc PRIVATE Cast/cast_icar_i2c.c)
		target_sources(hsvc PRIVATE Cast/cast_hid.c)
		add_definitions(-DCONFIG_HSVC_CAST_ICAR)
	endif()

	if (HSVC_CAST_ICAR_WIRELESS_ONLY)
		add_definitions(-DCONFIG_HSVC_CAST_ICAR_WIRELESS_ONLY)
	endif()

	if (HSVC_CAST_ICAR_WIRED_ONLY)
		add_definitions(-DCONFIG_HSVC_CAST_ICAR_WIRED_ONLY)
	endif()

	if (HSVC_CAST_ICAR_WIRELESS_AND_WIRED)
		add_definitions(-DCONFIG_HSVC_CAST_ICAR_WIRELESS_AND_WIRED)
	endif()

	if (HSVC_CAST_ACAR)
		target_sources(hsvc PRIVATE Cast/cast_acar.c)
		target_sources(hsvc PRIVATE Cast/cast_hid.c)
		add_definitions(-DCONFIG_HSVC_CAST_ACAR)
	endif()

	if (HSVC_CAST_ACAR_WIRELESS_ONLY)
		add_definitions(-DCONFIG_HSVC_CAST_ACAR_WIRELESS_ONLY)
	endif()

	if (HSVC_CAST_ACAR_WIRED_ONLY)
		add_definitions(-DCONFIG_HSVC_CAST_ACAR_WIRED_ONLY)
	endif()

	if (HSVC_CAST_ACAR_WIRELESS_AND_WIRED)
		add_definitions(-DCONFIG_HSVC_CAST_ACAR_WIRELESS_AND_WIRED)
	endif()

	if (HSVC_CAST_HID)
		target_sources(hsvc PRIVATE Cast/cast_hid.c)
		add_definitions(-DCONFIG_HSVC_CAST_HID)
	endif()

	if (HSVC_CAST_HID_MULTI_TOUCH)
		add_definitions(-DCONFIG_HSVC_CAST_HID_MULTI_TOUCH)
	endif()

	if (HSVC_CAST_HID_SINGLE_TOUCH)
		add_definitions(-DCONFIG_HSVC_CAST_HID_SINGLE_TOUCH)
	endif()

	target_sources(hsvc PRIVATE Cast/cast_scene.c)
	target_sources(hsvc PRIVATE Cast/cast_com.c)
endif()

if (HSVC_DISPLAYMGR)
	file(GLOB DISPLAYMGR_SRC
		DisplayMgr/display_mgr.c
	)
	target_sources(hsvc PRIVATE ${DISPLAYMGR_SRC})
endif()

if (HSVC_FOTA)
	file(GLOB FOTA_SRC
		Fota/fota.c
	)
	target_sources(hsvc PRIVATE ${FOTA_SRC})
endif()

if (HSVC_NETMGR)
	file(GLOB NETMGR_SRC
		NetMgr/net_mgr.c
	)
	target_sources(hsvc PRIVATE ${NETMGR_SRC})

	if (HSVC_NETMGR_AUTO_ACTIVE)
		add_definitions(-DCONFIG_HSVC_NETMGR_AUTO_ACTIVE)
	endif()
	if (HSVC_NETMGR_RTL8188FU)
		add_definitions(-DCONFIG_HSVC_NETMGR_RTL8188FU)
	endif()
	if (HSVC_NETMGR_RTL8188EU)
		add_definitions(-DCONFIG_HSVC_NETMGR_RTL8188EU)
	endif()
	if (HSVC_NETMGR_RTL8811CU)
		add_definitions(-DCONFIG_HSVC_NETMGR_RTL8811CU)
	endif()
	if (HSVC_NETMGR_RTL8822CU)
		add_definitions(-DCONFIG_HSVC_NETMGR_RTL8822CU)
	endif()
	if (HSVC_NETMGR_RTL8733BU)
		add_definitions(-DCONFIG_HSVC_NETMGR_RTL8733BU)
	endif()
	if (HSVC_NETMGR_RTL8822CS)
		add_definitions(-DCONFIG_HSVC_NETMGR_RTL8822CS)
	endif()
	if (HSVC_NETMGR_RTL8723AS)
		add_definitions(-DCONFIG_HSVC_NETMGR_RTL8723AS)
	endif()
	if (HSVC_NETMGR_ECR6600U)
		add_definitions(-DCONFIG_HSVC_NETMGR_ECR6600U)
	endif()
	if (HSVC_NETMGR_RTL8723BS)
		add_definitions(-DCONFIG_HSVC_NETMGR_RTL8723BS)
	endif()
	if (HSVC_NETMGR_RTL8733BS)
		add_definitions(-DCONFIG_HSVC_NETMGR_RTL8733BS)
	endif()
	if (HSVC_NETMGR_ATBM6132CU)
		add_definitions(-DCONFIG_HSVC_NETMGR_ATBM6132CU)
	endif()
	if (HSVC_NETMGR_ATBM6132CS)
		add_definitions(-DCONFIG_HSVC_NETMGR_ATBM6132CS)
	endif()
	if (HSVC_NETMGR_TXW901)
		add_definitions(-DCONFIG_HSVC_NETMGR_TXW901)
	endif()
	if (HSVC_NETMGR_RTL8731AU)
		add_definitions(-DCONFIG_HSVC_NETMGR_RTL8731AU)
	endif()
	if (HSVC_NETMGR_AIC8800D)
		add_definitions(-DCONFIG_HSVC_NETMGR_AIC8800D)
	endif()
endif()

if (HSVC_SYSMGR)
	file(GLOB SYSMGR_SRC
		SysMgr/sys_mgr.c
	)
	target_sources(hsvc PRIVATE ${SYSMGR_SRC})
endif()

if (HSVC_VIDEOMGR)
	file(GLOB VIDEOMGR_SRC
		VideoMgr/video_mgr.c
	)
	target_sources(hsvc PRIVATE ${VIDEOMGR_SRC})
endif()

if (HSVC_IPTVMGR)
	file(GLOB IPTVMGR_SRC
		IptvMgr/iptv_mgr.c
	)
	target_sources(hsvc PRIVATE ${IPTVMGR_SRC})

	if(HSVC_IPTVMGR_CMDS)
		add_definitions(-DCONFIG_HSVC_IPTVMGR_CMDS)
	endif()
if (HSVC_WOTV)
	file(GLOB WOTV_SRC
		WoTv/*.c
	)
	list(REMOVE_ITEM WOTV_SRC
		${CMAKE_CURRENT_SOURCE_DIR}/WoTv/wotv_test.c
	)
	target_sources(hsvc PRIVATE ${WOTV_SRC})
	target_link_libraries(hsvc PRIVATE wolfssl)

	if(HSVC_WOTV_TEST)
		target_sources(hsvc PRIVATE
			WoTv/wotv_test.c
		)
	endif()
endif()
endif()

if (HSVC_EBOOK)
	file(GLOB EBOOK_SRC
		Ebook/*.c
	)
	target_sources(hsvc PRIVATE ${EBOOK_SRC})

	if(HSVC_EBOOK_ENCODER_UTF8)
		add_definitions(-DCONFIG_HSVC_EBOOK_ENCODER_UTF8)
	endif()

	if(HSVC_EBOOK_ENCODER_GBK)
		add_definitions(-DCONFIG_HSVC_EBOOK_ENCODER_GBK)
	endif()

	if(HSVC_EBOOK_ENCODER_UTF16LE)
		add_definitions(-DCONFIG_HSVC_EBOOK_ENCODER_UTF16LE)
	endif()

	if(HSVC_EBOOK_ENCODER_UTF16BE)
		add_definitions(-DCONFIG_HSVC_EBOOK_ENCODER_UTF16BE)
	endif()

	if(HSVC_EBOOK_PDF)
		add_definitions(-DCONFIG_HSVC_EBOOK_PDF)
	endif()
endif()

if (HSVC_CVBSRX)
	file(GLOB CVBSRX_SRC
		CvbsRx/hsvc_cvbsrx.c
	)
	target_sources(hsvc PRIVATE ${CVBSRX_SRC})
endif()

if (HSVC_HDMIRX)
	file(GLOB HDMIRX_SRC
		HdmiRx/hsvc_hdmirx.c
	)
	target_sources(hsvc PRIVATE ${HDMIRX_SRC})

	if (HSVC_HDMIRX_CEC)
		add_definitions(-DCONFIG_HSVC_HDMIRX_CEC)
	endif()
endif()

if (HSVC_VDEC)
	file(GLOB VDEC_SRC
		VideoDec/hsvc_vdec.c
	)
	target_sources(hsvc PRIVATE ${VDEC_SRC})
endif()

if (HSVC_HDMITX)
	file(GLOB HDMITX_SRC
		HdmiTx/hsvc_hdmitx.c
	)
	target_sources(hsvc PRIVATE ${HDMITX_SRC})
endif()

if (HSVC_NETUPG)
	file(GLOB NETUPG_SRC
		NetUpg/net_upg.c
	)
	target_sources(hsvc PRIVATE ${NETUPG_SRC})
endif()

if (HSVC_UART)
	file(GLOB UART_SRC
		Uart/hsvc_uart.c
	)
	target_sources(hsvc PRIVATE ${UART_SRC})
endif()

if (HSVC_DISPLAYLINK)
	file(GLOB DISPLAYLINK_SRC
		DisplayLink/displaylink.c
	)
	target_sources(hsvc PRIVATE ${DISPLAYLINK_SRC})
	target_link_libraries(hsvc PRIVATE displaylink)
endif()

if (HSVC_GPIO)
	file(GLOB GPIO_SRC
		GPIO/hsvc_gpio.c
	)
	target_sources(hsvc PRIVATE ${GPIO_SRC})
endif()

if (HSVC_LED_RGB)
	file(GLOB LED_RGB_SVC_SRC
		LedRgb/hsvc_led_rgb.c
	)
	target_sources(hsvc PRIVATE ${LED_RGB_SVC_SRC})
endif()
if (HSVC_I2C)
	file(GLOB I2C_SRC
		I2C/*.c
	)
	target_sources(hsvc PRIVATE ${I2C_SRC})
endif()

if(HSVC_CS2313)
		add_definitions(-DCONFIG_HSVC_CS2313)
	endif()


if (HSVC_FM)
	file(GLOB_RECURSE FM_SRC
		Fm/*.c
	)
	target_sources(hsvc PRIVATE ${FM_SRC})

	if(HSVC_QN_8035)
		add_definitions(-DCONFIG_HSVC_QN_8035)
	endif()
	if(HSVC_GF35)
		add_definitions(-DCONFIG_HSVC_GF35)
	endif()
endif()

if (HSVC_HTTPD)
	file(GLOB HTTPD_SRC
		HttpdMgr/httpd_mgr.c
	)
	target_sources(hsvc PRIVATE ${HTTPD_SRC})
endif()

if (HSVC_3RD_BTMUSIC)
	file(GLOB BTMUSIC_SRC
		3rdparty/btmusic/btmusic.c
		3rdparty/api/hsvc_btmusic_api.cpp
	)
	target_sources(hsvc PRIVATE ${BTMUSIC_SRC})
endif()

if (HSVC_REVERSING)
	file(GLOB REVERSING_SRC
		Reversing/reversing.c
	)
	target_sources(hsvc PRIVATE ${REVERSING_SRC})

	if (HSVC_REVERSING_CAMERA_DVP)
		add_definitions(-DCONFIG_BR2_PACKAGE_HSVC_REVERSING_CAMERA_DVP)
	endif()

	if (HSVC_REVERSING_CAMERA_CVBS)
		add_definitions(-DCONFIG_BR2_PACKAGE_HSVC_REVERSING_CAMERA_CVBS)
	endif()

	if (HSVC_REVERSING_CAMERA_USB)
		add_definitions(-DCONFIG_BR2_PACKAGE_HSVC_REVERSING_CAMERA_USB)
	endif()
endif()

if (HSVC_SCREENSHOT)
	file(GLOB HSVC_SCREENSHOT_SRC
		Screenshot/screenshot.c
	)
	target_sources(hsvc PRIVATE ${HSVC_SCREENSHOT_SRC})
endif()

if (HSVC_PWM)
	file(GLOB HSVC_PWM_SRC
		Pwm/pwm.c
	)
	target_sources(hsvc PRIVATE ${HSVC_PWM_SRC})
endif()

if (HSVC_HDMI_NET_DISPLAY)
	set(HSVC_HDMI_NET_DISPLAY_SRC
		HdmiNetDisplay/hdmi_net_display.c
		HdmiNetDisplay/runtime/display_source.c
		HdmiNetDisplay/runtime/display_sink.c
		HdmiNetDisplay/runtime/decoder.c
		HdmiNetDisplay/runtime/frame_cache.c
		HdmiNetDisplay/runtime/hnd_crc32.c
		HdmiNetDisplay/runtime/protocol.c
		HdmiNetDisplay/runtime/transport.c
		HdmiNetDisplay/runtime/third_party/kcp/ikcp.c
		HdmiNetDisplay/runtime/queue.c
		HdmiNetDisplay/runtime/jenc_rdo.c
		HdmiNetDisplay/runtime/pair_edid.c
		HdmiNetDisplay/runtime/pair_edid_template.c
		HdmiNetDisplay/runtime/pair_hw.c
	)
	set_source_files_properties(
		HdmiNetDisplay/runtime/decoder.c
		HdmiNetDisplay/runtime/display_sink.c
	)
	target_sources(hsvc PRIVATE ${HSVC_HDMI_NET_DISPLAY_SRC})
endif()

include(MP5/mp5.cmake)
include(hsvcScene/hsvcScene.cmake)

file(GLOB HSVC_API_SRC CONFIGURE_DEPENDS api/*.cpp)
target_sources(hsvc PRIVATE ${HSVC_API_SRC})

install(TARGETS hsvc LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
install(FILES ${HEADERS} DESTINATION include/hsvc)
