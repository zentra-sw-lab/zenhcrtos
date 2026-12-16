# BTMUSIC模块的CMake配置
if(HSVC_BTMUSIC)
    file(GLOB BTMUSIC_SRC
        btmusic.c
        btmusic_api.cpp
    )

    add_library(btmusic STATIC ${BTMUSIC_SRC})
    target_include_directories(btmusic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
endif()