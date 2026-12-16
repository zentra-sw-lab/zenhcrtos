cmake_minimum_required(VERSION 3.0.0)
project(samgr)
add_compile_options(-g)

if(WIN32)
	set(CMAKE_BUILD_TYPE "debug")
else()
	set(CMAKE_BUILD_TYPE "release")
endif()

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

if(WIN32)
	set(LIB_TYPE STATIC)
elseif(HCRTOS)
	set(LIB_TYPE STATIC)
else()
	set(LIB_TYPE SHARED)
endif()

set(SAMGR_LOG_COMPILE_LEVEL 2 CACHE STRING "Samgr Log Level")

add_definitions(-DHILOG_COMPILE_LEVEL=${SAMGR_LOG_COMPILE_LEVEL})
add_definitions(-DIUnknown=SamgrIUnknown)
add_definitions(-D_GNU_SOURCE)

file(GLOB_RECURSE HEADERS
		"interfaces/kits/samgr/*.h"
		"interfaces/kits/communication/broadcast/*.h"
		"utils_lite/include/*h"
		)

include_directories(
		    ./interfaces/kits/communication/broadcast
		    ./utils_lite/include
		    ./interfaces/kits/samgr
		    ./interfaces/kits/registry
		    ./samgr/adapter
		    ./samgr/registry
		    ./bootstrap_lite
                   )

file(GLOB SAMGR_SRC
		bootstrap_lite/bootstrap_service.c
		communication/broadcast/source/broadcast_service.c
		communication/broadcast/source/pub_sub_feature.c
		communication/broadcast/source/pub_sub_implement.c
		samgr/registry/service_registry.c
		samgr/source/hlist_sort.c
		samgr/source/hsm.c
		samgr/source/samgr_lite.c
		samgr/source/common.c
		samgr/source/feature.c
		samgr/source/iunknown.c
		samgr/source/message.c
		samgr/source/service.c
		samgr/source/task_manager.c
		samgr/source/session.c
		samgr/adapter/posix/lock_free_queue.c
		samgr/adapter/posix/memory_adapter.c
		samgr/adapter/posix/queue_adapter.c
		samgr/adapter/posix/thread_adapter.c
		samgr/adapter/posix/time_adapter.c
    )

if(WIN32)
	file(GLOB_RECURSE MINGW_ADAPTER_HEADERS "mingw_adapter/*.h")
	file(GLOB MINGW_ADAPTER_SRC mingw_adapter/times.c)
	include_directories(./mingw_adapter)
endif()

if (SAMGR_RPC_USB OR SAMGR_RPC_SOCKET OR SAMGR_RPC_UART)
	file(GLOB SAMGR_RPC_SRC samgr_rpc/*.c)
endif()

if (SAMGR_RPC_USB)
	add_definitions(-DSAMGR_RPC_USB)
	add_definitions(-DSAMGR_RPC_USBPORT=${SAMGR_RPC_USBPORT})
endif()

if (SAMGR_RPC_SOCKET)
	add_definitions(-DSAMGR_RPC_SOCKET)
	add_definitions(-DSAMGR_RPC_SOCKET_PORT=${SAMGR_RPC_SOCKET_PORT})
endif()

if (SAMGR_RPC_UART)
	add_definitions(-DSAMGR_RPC_UART)
	add_definitions(-DSAMGR_RPC_UART_DEVICE="${SAMGR_RPC_UART_DEVICE}")
endif()

if(SOC_HC15XX)
	add_definitions(-DSOC_HC15XX)
endif()

add_library(samgr ${LIB_TYPE} ${SAMGR_SRC} ${SAMGR_RPC_SRC} ${MINGW_ADAPTER_SRC})
install(TARGETS samgr LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
install(FILES ${HEADERS} ${MINGW_ADAPTER_HEADERS} DESTINATION include/samgr)
