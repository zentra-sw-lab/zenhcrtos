
# 获取当前CMakeLists.txt文件的路径
get_filename_component(CURRENT_LIST_DIR "${CMAKE_CURRENT_LIST_FILE}" PATH)

# 获取当前文件夹的名字
get_filename_component(PROJECT_NAME "${CURRENT_LIST_DIR}" NAME)

# 将project()指定为当前文件夹的名字
project(${PROJECT_NAME})

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB SOURCES "*.c" "*.cpp")

add_library(${PROJECT_NAME} STATIC ${SOURCES})