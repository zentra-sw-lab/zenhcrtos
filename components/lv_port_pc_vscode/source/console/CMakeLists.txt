project(console)

include_directories(
                    include
                   )

add_definitions(-DCONFIG_LIB_CONSOLE)
add_definitions(-D_GNU_SOURCE)

file(GLOB CONSOLE_SRC "console.c")

add_library(console STATIC ${CONSOLE_SRC})
