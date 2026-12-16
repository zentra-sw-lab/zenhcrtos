
project(utils)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB SOURCES "focus_tracker.c" "actions_common.cpp")

add_library(utils STATIC ${SOURCES})
