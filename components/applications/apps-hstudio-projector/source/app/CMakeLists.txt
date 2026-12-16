
# 获取当前CMakeLists.txt文件的路径
get_filename_component(CURRENT_LIST_DIR "${CMAKE_CURRENT_LIST_FILE}" PATH)

# 获取当前文件夹的名字
get_filename_component(PROJECT_NAME "${CURRENT_LIST_DIR}" NAME)

# 将project()指定为当前文件夹的名字
project(${PROJECT_NAME})

if(WIN32)
	set(LIB_TYPE STATIC)
else()
	set(LIB_TYPE SHARED)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB SOURCES "*.c" "*.cpp")

if(BR2_PACKAGE_PROJECTOR_FLATTEN_FILELIST)
	file(GLOB FILES_TO_EXCLUDE "actions_idd_filelist.cpp")
else()
	file(GLOB FILES_TO_EXCLUDE "actions_idd_filelist2.cpp")
endif()

list(REMOVE_ITEM SOURCES ${FILES_TO_EXCLUDE})

add_library(${PROJECT_NAME} ${LIB_TYPE} ${SOURCES})
