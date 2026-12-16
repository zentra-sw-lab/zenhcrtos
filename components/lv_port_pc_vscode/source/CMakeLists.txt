cmake_minimum_required(VERSION 3.10)
project(lvgl)

# PROJECTOR_LITE: compiling for projector lite, it may only media player+usb cast functions
# set(PROJECTOR_LITE TRUE)
# PROJECTOR_SPLIT: compiling for projector split, it may split wirelesscast
# set(PROJECTOR_SPLIT TRUE)

set(CMAKE_C_STANDARD 11) # C11
set(CMAKE_CXX_STANDARD 17) # C17
set(CMAKE_CXX_STANDARD_REQUIRED ON)


set(UI_LIB_PATH ${PROJECT_SOURCE_DIR}/hstudio-ui)

execute_process(COMMAND ${CMAKE_COMMAND} -E remove_directory ${CMAKE_BINARY_DIR})

include_directories(
                    ${PROJECT_SOURCE_DIR}
                    ${SDL2_INCLUDE_DIRS}
                    ${PROJECT_SOURCE_DIR}/include
                    ${PROJECT_SOURCE_DIR}/include/hsvc
                    ${PROJECT_SOURCE_DIR}/lvgl
                    ${PROJECT_SOURCE_DIR}/lvgl/hc-porting/zlib/include
                    ${PROJECT_SOURCE_DIR}/app
                    ${UI_LIB_PATH}
                    ${PROJECT_SOURCE_DIR}/utils
                    ${PROJECT_SOURCE_DIR}/console/include
                    ${PROJECT_SOURCE_DIR}/hsvc/include
                   )

file(GLOB_RECURSE INCLUDES "lv_drivers/*.h" "lvgl/demos/*.h" "lvgl/*.h")
file(GLOB_RECURSE SOURCES "lv_drivers/*.c" "lvgl/demos/*.c" "lvgl/src/*.c" "lvgl/hc-porting/*.c" "hsvc/api/*.cpp")
file(GLOB_RECURSE HSVC_SOURCES)     # Manually add the hsvc source file here

set(EXECUTABLE_OUTPUT_PATH ${PROJECT_SOURCE_DIR}/bin)
set(CMAKE_CXX_FLAGS "-O0")
add_compile_options(-O0 -Wno-error=int-conversion)

find_package(SDL2 REQUIRED SDL2)

add_subdirectory(app)
add_subdirectory(utils)
add_subdirectory(console)
add_subdirectory(samgr)
add_subdirectory(samgr-pc)

link_directories(${UI_LIB_PATH})
link_directories(app)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "$ENV{USERPROFILE}/Desktop")
add_executable(mainUsb mouse_cursor_icon.c ${SOURCES} main.c ${INCLUDES})
target_compile_options(mainUsb PRIVATE -DUSE_RPC_SAMGR)
add_executable(mainLocal mouse_cursor_icon.c ${SOURCES} ${HSVC_SOURCES} main.c ${INCLUDES})
target_compile_options(mainLocal PRIVATE -DCONFIG_LIB_CONSOLE -DUSE_CONSOLE -DUSE_LOCAL_SAMGR)
add_executable(mainSocket mouse_cursor_icon.c ${SOURCES} main.c ${INCLUDES})
target_compile_options(mainSocket PRIVATE -DUSE_RPC_SAMGR)

add_compile_definitions(LV_CONF_INCLUDE_SIMPLE)

file(GLOB UI_SOURCES "${UI_LIB_PATH}/*.c" "${UI_LIB_PATH}/*.cpp")
if(UI_SOURCES)
    add_subdirectory(${UI_LIB_PATH})
endif()

target_link_libraries(mainUsb PRIVATE SDL2 usb-1.0 ui app utils samgr_pc_usb stdc++ usb-1.0)
target_link_libraries(mainSocket PRIVATE SDL2 usb-1.0 ui app utils samgr_pc_socket stdc++ usb-1.0)
target_link_libraries(mainLocal PRIVATE SDL2 usb-1.0 ui app utils console "-Wl,--whole-archive" samgr "-Wl,--no-whole-archive" stdc++ usb-1.0)

set(HC_PORTING_ZLIB_STATIC ${PROJECT_SOURCE_DIR}/lvgl/hc-porting/zlib/lib/libz.a)
if(EXISTS ${HC_PORTING_ZLIB_STATIC})
    target_link_libraries(mainUsb PRIVATE ${HC_PORTING_ZLIB_STATIC})
    target_link_libraries(mainSocket PRIVATE ${HC_PORTING_ZLIB_STATIC})
    target_link_libraries(mainLocal PRIVATE ${HC_PORTING_ZLIB_STATIC})
endif()

add_custom_target(run COMMAND ${EXECUTABLE_OUTPUT_PATH}/main)
