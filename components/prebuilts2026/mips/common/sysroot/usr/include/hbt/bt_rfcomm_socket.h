/**
 * @file bt_rfcomm_socket.h
 * @brief RFCOMM socket API for app: listen, connect, and standard socket read/write on fd.
 *
 * App uses bt_rfcomm_listen / bt_rfcomm_connect to get an fd, then uses standard
 * read/write/poll/close on that fd. After a connection is signalled, use
 * bt_rfcomm_get_accept_socket_fd() when SCM_RIGHTS is not available to get the data fd.
 */

#ifndef BT_RFCOMM_SOCKET_H
#define BT_RFCOMM_SOCKET_H

#include "hbt/bt_api_types.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** iAP2 service UUIDs (128-bit, Little-Endian). */
/* Accessory/Device service (server): 00000000-DECA-FADE-DECA-DEAFDECACA FF */
static const uint8_t BT_RFCOMM_UUID_IAP2_DEVICE[16] = {
    0xFF, 0xCA, 0xCA, 0xDE, 0xAF, 0xDE, 0xCA, 0xDE,
    0xDE, 0xFA, 0xCA, 0xDE, 0x00, 0x00, 0x00, 0x00
};

/* iPhone/Apple Device service (client target/reverse connect): 00000000-DECA-FADE-DECA-DEAFDECACA FE */
static const uint8_t BT_RFCOMM_UUID_IAP2_IPHONE[16] = {
    0xFE, 0xCA, 0xCA, 0xDE, 0xAF, 0xDE, 0xCA, 0xDE,
    0xDE, 0xFA, 0xCA, 0xDE, 0x00, 0x00, 0x00, 0x00
};

/* Deprecated: original generic name pointing to Device UUID */
#define BT_RFCOMM_UUID_IAP2 BT_RFCOMM_UUID_IAP2_DEVICE

/** Connect signal read from listen/connect fd; layout matches stack sock_connect_signal_t. */
typedef struct {
    int16_t size;
    uint8_t bd_addr[6];
    int32_t channel;
    int32_t status;
    uint16_t max_tx_packet_size;
    uint16_t max_rx_packet_size;
    uint32_t slot_id;
} __attribute__((packed)) bt_rfcomm_connect_signal_t;

/** Flags for listen/connect (match BTSOCK_FLAG_*). */
#define BT_RFCOMM_FLAG_ENCRYPT  1
#define BT_RFCOMM_FLAG_AUTH     (1 << 1)
#define BT_RFCOMM_FLAG_NO_SDP   (1 << 2)

/**
 * @brief Start RFCOMM listen (server).
 * @param service_name Service name for SDP (e.g. "iAP2").
 * @param uuid128      128-bit service UUID (16 bytes); use BT_RFCOMM_UUID_IAP2 for iAP2.
 * @param channel      RFCOMM channel: 0 = auto-allocate, 1-30 = specific channel.
 * @param sock_fd      On success, receives the listen fd (read connect signals and optionally data).
 * @param flags        BT_RFCOMM_FLAG_ENCRYPT | BT_RFCOMM_FLAG_AUTH recommended.
 * @param app_uid      Application UID (0 if not used).
 * @return 0 on success, negative bt_status_t on failure.
 */
int bt_rfcomm_listen(const char* service_name, const uint8_t* uuid128, int channel,
                     int* sock_fd, int flags, int app_uid);

/**
 * @brief Connect to remote RFCOMM service (client).
 * When connecting to a phone's iAP2 service, pass channel 0 and uuid128 =
 * BT_RFCOMM_UUID_IAP2; the stack will perform SDP discovery on the remote
 * device to find the RFCOMM channel for that service, then connect.
 *
 * @param addr     Remote Bluetooth address.
 * @param uuid128 128-bit service UUID (16 bytes); use BT_RFCOMM_UUID_IAP2 for iAP2.
 * @param channel RFCOMM channel: 0 = use SDP to find channel, 1-30 = specific channel.
 * @param sock_fd On success, receives the socket fd (read connect signal then use for data).
 * @param flags   BT_RFCOMM_FLAG_ENCRYPT | BT_RFCOMM_FLAG_AUTH recommended.
 * @param app_uid Application UID (0 if not used).
 * @return 0 on success, negative bt_status_t on failure.
 */
int bt_rfcomm_connect(const bt_addr_t* addr, const uint8_t* uuid128, int channel,
                      int* sock_fd, int flags, int app_uid);

/**
 * @brief Get data fd after accept (when SCM_RIGHTS is not supported).
 * @param slot_id From bt_rfcomm_connect_signal_t.slot_id after reading from listen fd.
 * @param addr    Remote address from bt_rfcomm_connect_signal_t.bd_addr.
 * @return Data fd on success, -1 on failure.
 */
int bt_rfcomm_get_accept_socket_fd(uint32_t slot_id, const bt_addr_t* addr);

#ifdef __cplusplus
}
#endif

#endif /* BT_RFCOMM_SOCKET_H */
