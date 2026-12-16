file(GLOB SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

set(CMAKE_INSTALL_RPATH "$ORIGIN")
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)

set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
find_package(ZLIB REQUIRED)
find_package(PNG REQUIRED)

add_executable(png_transcode ${SOURCE})

target_include_directories(png_transcode PRIVATE
	"${ZLIB_INCLUDE_DIR}"
	"${PNG_INCLUDE_DIR}"
)

target_link_libraries(png_transcode PRIVATE ZLIB::ZLIB PNG::PNG)

install(TARGETS png_transcode RUNTIME DESTINATION usr/bin)
