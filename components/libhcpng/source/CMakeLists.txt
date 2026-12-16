cmake_minimum_required(VERSION 3.10)

project(libhcpng C)

set(CMAKE_C_STANDARD 11)

# 根据外部定义的 CONFIG_SOC_HC17XX 选择实现版本
if(DEFINED CONFIG_SOC_HC17XX)
    # HC17XX 实现
    add_library(hcpng STATIC
        src/h17xx/lz77_table.c
        src/h17xx/png_proc.c
        src/h17xx/png_api.c
    )
    target_include_directories(hcpng PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/h17xx
    )
else()
    # 默认实现
    add_library(hcpng STATIC
        src/default/png_api.c
    )
endif()

target_include_directories(hcpng PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

install(TARGETS hcpng ARCHIVE DESTINATION lib)
install(FILES
    include/png_api.h
    include/png_type.h
    DESTINATION include/hcpng
)

message(STATUS "libhcpng: ${CMAKE_CURRENT_LIST_DIR}")
