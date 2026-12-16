project(samgr_pc)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB USB_SAMGR_SOURCES "samgr_rpc.c" "samgr_rpc_usb.cpp")
file(GLOB SOCKET_SAMGR_SOURCES "samgr_rpc.c" "samgr_rpc_socket.cpp")

add_library(samgr_pc_usb STATIC ${USB_SAMGR_SOURCES})
add_library(samgr_pc_socket STATIC ${SOCKET_SAMGR_SOURCES})

target_link_libraries(samgr_pc_socket ws2_32)

target_compile_definitions(samgr_pc_socket PRIVATE 
    SAMGR_RPC_SOCKET_IP="192.168.1.118"
    SAMGR_RPC_SOCKET_PORT=12354
)