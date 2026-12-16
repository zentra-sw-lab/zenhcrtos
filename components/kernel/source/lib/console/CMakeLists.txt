cmake_minimum_required(VERSION 3.0.0)
project(console)

set(CMAKE_BUILD_TYPE "release")

include_directories(
	"./"
)

file(GLOB CONSOLE_SRC
	"console.c"
)

file(GLOB_RECURSE HEADERS
	"./kernel/lib/console.h"
)

add_definitions(-DCONFIG_LIB_CONSOLE)

add_library(console SHARED ${CONSOLE_SRC}) 
install(TARGETS console LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
install(FILES ${HEADERS} DESTINATION include/kernel/lib)
