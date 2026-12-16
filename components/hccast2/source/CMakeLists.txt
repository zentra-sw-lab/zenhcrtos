cmake_minimum_required(VERSION 3.0.0)
project(hccast)
set(CMAKE_BUILD_TYPE "release")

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

if(HCRTOS)
add_definitions(-DHC_RTOS -O1)
set(LIB_TYPE STATIC)
else()
add_definitions(-DHC_LINUX -O1)
set(LIB_TYPE SHARED)
endif()

if(WIFI_RTL8188ETV_SUPPORT OR
    WIFI_RTL8188FU_SUPPORT OR
    WIFI_RTL8811CU_SUPPORT OR
    WIFI_RTL8822CU_SUPPORT OR
    WIFI_RTL8723BS_SUPPORT OR
    WIFI_RTL8733BU_SUPPORT OR
    WIFI_RTL8733BS_SUPPORT OR
    WIFI_NXP8987_SUPPORT
    )
    add_definitions(-DWIFI_RTL_SUPPORT -DWIFI_WPAS_SUPPORT)
endif()

if(WIFI_ATBM6132CU_SUPPORT OR
    WIFI_ATBM6132CS_SUPPORT)
    add_definitions(-DWIFI_ATBM_SUPPORT -DWIFI_WPAS_SUPPORT)
endif()

if(WIFI_AIC8800D_SUPPORT)
    add_definitions(-DWIFI_AIC8800D_SUPPORT -DWIFI_WPAS_SUPPORT)
endif()

if(WIFI_NXP8987_SUPPORT)
    add_definitions(-DWIFI_NXP_SUPPORT)
endif()

if(WIFI_ECR6600U_SUPPORT)
    add_definitions(-DWIFI_ECR_SUPPORT -DWIFI_WPAS_SUPPORT)
endif()

if(WIFI_TXW901_SUPPORT)
    add_definitions(-DWIFI_TXW_SUPPORT)
endif()

include_directories(
                    ./inc
                    ./udhcp
                    ./common
                    ./httpd
                    ./wifi_mgr
                    ./aircast
                    ./dlna
                    ./miracast
                    ./udhcp
                    ./um
                    ./hcar
		    ${LIBNL_INC}
                   )

file(GLOB LIBHCCAST_COMMON
     common/hccast_dsc.c
     common/hccast_av.c
     common/hccast_log.c
     common/hccast_list.c
     common/hccast_list_iterator.c
     common/hccast_list_node.c
     common/hccast_sys.c
     )

file (GLOB LIBHCCAST_NETWORK
        common/hccast_net.c
        wifi_mgr/hccast_wifi_iw.c
        wifi_mgr/hccast_wifi_mgr.c
        wifi_mgr/hccast_wifi_ctrl.c
        wifi_mgr/hccast_wifi_ctrl_wpas.c
        wifi_mgr/hccast_wifi_ctrl_wpas_ecr.c
        wifi_mgr/hccast_wifi_ctrl_wpas_atbm.c
        wifi_mgr/hccast_wifi_ctrl_wpas_aic.c
        wifi_mgr/hccast_wifi_ctrl_drv.c
        wifi_mgr/hccast_p2p_ctrl.c
        wifi_mgr/hccast_p2p_ctrl_wext.c
        wifi_mgr/hccast_p2p_ctrl_nl.c
        wifi_mgr/hccast_wifi_nl80211.c
    )

file (GLOB LIBHCCAST_DHCP
        udhcp/options.c
        udhcp/socket.c
        udhcp/packet.c
        udhcp/pidfile.c
        udhcp/dhcpd.c
        udhcp/arpping.c
        udhcp/files.c
        udhcp/leases.c
        udhcp/serverpacket.c
        udhcp/dhcpc.c
        udhcp/clientpacket.c
        udhcp/script.c
        udhcp/dns_access.c
    )

file(GLOB LIBHCCAST_UM
     um/hccast_um_api.c
     um/hccast_um_avplayer.c
     um/hccast_aum_service.c
     um/hccast_ium_service.c
    )
    
if(AIRMIRROR_P30)
	add_definitions(-DAIRMIRROR_P30)
endif()

if(SOC_HC15XX)
	add_definitions(-DSOC_HC15XX)
endif()

if(WEB_CSTM_P1)
	add_definitions(-DWEB_CSTM_P1)
endif()

if(HCCAST_AIRP2P)
	add_definitions(-DSUPPORT_AIRP2P)
endif()

add_library(hccast2-com ${LIB_TYPE} ${LIBHCCAST_COMMON})
install(TARGETS hccast2-com LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)

if(NETWORK_API)
	add_library(hccast2-net ${LIB_TYPE} ${LIBHCCAST_NETWORK} ${LIBHCCAST_DHCP})
	install(TARGETS hccast2-net LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
endif()

if(HCCAST_AIRCAST)
	file(GLOB LIBHCCAST_AIRCAST
			aircast/hccast_air_service.c
			aircast/hccast_air_avplayer.c
			aircast/hccast_air_api.c
		)
	add_definitions(-DSUPPORT_AIRCAST)
endif()

if(HCCAST_AIRCAST_MIRROR_ONLY)
	add_definitions(-DAIRCAST_SUPPORT_MIRROR_ONLY)
endif()

if(HCCAST_DLNA)
	file(GLOB LIBHCCAST_DLNA
     		dlna/hccast_dlna_service.c
    	)
	add_definitions(-DSUPPORT_DLNA)
endif()

if(HCCAST_MIRACAST)
	file(GLOB LIBHCCAST_MIRACAST
     		miracast/hccast_mira_service.c
     		miracast/hccast_mira_avplayer.c
    	)
	add_definitions(-DSUPPORT_MIRACAST)
endif()

if(HCCAST_HCLINK)
	file(GLOB LIBHCCAST_HCLINK
		hclink/hccast_hclink_service.c
		hclink/hccast_hclink_avplayer.c
    	)
	add_definitions(-DSUPPORT_HCLINK)
endif()

if(HCCAST_UM)
	add_definitions(-DSUPPORT_UM)
	add_library(hccast2-um ${LIB_TYPE} ${LIBHCCAST_UM})
	install(TARGETS hccast2-um LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
endif()

if(HCCAST_DIAL)
	file(GLOB LIBHCCAST_DIAL
            dlna/hccast_dial_service.c
            dlna/hccast_dial_api.c
    	)
	add_definitions(-DSUPPORT_DIAL)
endif()

if(HCCAST_IPTV)
	file(GLOB LIBHCCAST_IPTV
		iptv/hccast_iptv.c
		iptv/hccast_iptv_api.c
	)
	add_definitions(-DSUPPORT_IPTV)

if(IPTV_HMODULE)
	add_definitions(-DIPTV_HMODULE)
endif()

if(IPTV_SUPPORT_UPDATE)
	add_definitions(-DIPTV_SUPPORT_UPDATE)
endif()
endif()

if(HCCAST_UM_SLAVE)
	add_definitions(-DSUPPORT_UM_SLAVE)
endif()

if(WIRELESS_CASTING)
	file(GLOB LIBHCCAST_WIRELESS
		httpd/hccast_httpd_service.c
		httpd/hccast_web_interface.c
	)
	add_library(hccast2-wl ${LIB_TYPE} ${LIBHCCAST_WIRELESS} ${LIBHCCAST_DLNA} ${LIBHCCAST_AIRCAST} ${LIBHCCAST_MIRACAST} ${LIBHCCAST_DIAL} ${LIBHCCAST_HCLINK})
	install(TARGETS hccast2-wl LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
endif()

if(HCCAST_IPTV)
	file(GLOB LIBHCCAST_IPTV
		iptv/hccast_iptv.c
		iptv/hccast_iptv_api.c
	)
	add_library(hccast2-iptv ${LIB_TYPE} ${LIBHCCAST_IPTV})
	install(TARGETS hccast2-iptv LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
endif()

if(HCCAST_HCAR_CP)
	file(GLOB LIBHCCAST_HCAR_CP
			hcar/hccast_icar.c
			hcar/hccast_icar_avplayer.c
			hcar/hccast_icar_converter.c
			hcar/hccast_icar_api.c
		)
	add_definitions(-DSUPPORT_HCAR_CP)
endif()

if(HCCAST_HCAR_AA)
	file(GLOB LIBHCCAST_HCAR_AA
			hcar/hccast_acar.c
			hcar/hccast_acar_avplayer.c
		)
	add_definitions(-DSUPPORT_HCAR_AA)
endif()

if(HCCAST_HCAR)
	file(GLOB LIBHCCAST_HCAR
			hcar/hccast_hcar_msg.c
			hcar/hccast_hcar_hotplug.c
		)
	add_library(hccast2-hcar ${LIB_TYPE} ${LIBHCCAST_HCAR} ${LIBHCCAST_HCAR_CP} ${LIBHCCAST_HCAR_AA})
	install(TARGETS hccast2-hcar LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
endif()
