cmake_minimum_required(VERSION 3.8.0)
project(modtest2)
set(CMAKE_BUILD_TYPE "debug")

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
message(STATUS "Project top dir:                           ${PROJECT_TOP_DIR}")
message(STATUS "Project module cflags:                     ${PROJECT_MODULE_CFLAGS}")
message(STATUS "Project module ldflags:                    ${PROJECT_MODULE_LDFLAGS}")

set(MODULE_NAME modtest2)

if(HMODULE)
set(LIB_TYPE OBJECT)
elseif(HCRTOS)
set(LIB_TYPE STATIC)
else()
set(LIB_TYPE SHARED)
endif()

if(HMODULE)
separate_arguments(MODULE_CFLAGS UNIX_COMMAND "${PROJECT_MODULE_CFLAGS}")
separate_arguments(MODULE_LDFLAGS UNIX_COMMAND "${PROJECT_MODULE_LDFLAGS}")
add_compile_options(${MODULE_CFLAGS})
set(LINK_FLAGS ${MODULE_LDFLAGS})
endif()

file(GLOB_RECURSE HEADERS
	"modtest2.h"
    )

file(GLOB MODTEST2_SRC
	main.c
	other.c
    )

add_library(${MODULE_NAME} ${LIB_TYPE} ${MODTEST2_SRC})
if(HMODULE)
install(TARGETS ${MODULE_NAME} LIBRARY DESTINATION lib OBJECTS DESTINATION lib)
else()
install(TARGETS ${MODULE_NAME} LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
endif()

if(HMODULE)
add_custom_command(
    OUTPUT ${MODULE_NAME}.mod
    COMMAND ${CMAKE_LINKER} -r ${LINK_FLAGS} -T ${PROJECT_TOP_DIR}/components/ld/kmodule.ld $<TARGET_OBJECTS:${MODULE_NAME}> -o ${MODULE_NAME}.mod
    DEPENDS ${MODULE_NAME}
    COMMENT "Create HiChip Kernel Object"
    COMMAND_EXPAND_LISTS
)
add_custom_target(merge_objects ALL
    DEPENDS ${MODULE_NAME}.mod
)
install(FILES ${MODULE_NAME}.mod DESTINATION lib)
endif()

install(FILES ${HEADERS} DESTINATION include)
