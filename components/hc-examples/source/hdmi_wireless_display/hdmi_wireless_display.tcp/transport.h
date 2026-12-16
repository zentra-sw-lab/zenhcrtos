#ifndef _TRANSPORT_H_
#define _TRANSPORT_H_

#include "common.h"
#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>
#include <netinet/in.h>

/* Socket handle */
typedef int transport_sock_t;

#define TRANSPORT_INVALID_SOCK  (-1)

typedef struct transport_udp_stats {
	unsigned int timeout_cnt;
	unsigned int recv_cnt;
} transport_udp_stats_t;

/* Create socket: for source (client) pass port=0 and gets ephemeral port;
 * for sink (server) pass AUDIO_DATA_PORT or VIDEO_DATA_PORT.
 * Returns TRANSPORT_INVALID_SOCK on error. */
transport_sock_t transport_socket_create(uint16_t port, int is_udp);

/* Sink only: create listening socket. TCP only. */
transport_sock_t transport_listen_create(uint16_t port);

/* Close socket */
void transport_socket_close(transport_sock_t *sock);

/* TCP: send exact size. Returns 0 on success, -1 on error. */
int transport_tcp_send(transport_sock_t sock, const void *data, size_t size);

/* TCP: send two buffers as one writev call (header + payload). Returns 0 on success, -1 on error. */
int transport_tcp_send2(transport_sock_t sock,
			const void *hdr, size_t hdr_size,
			const void *payload, size_t payload_size);

/* TCP: recv exact size. Returns 0 on success, -1 on error/peer closed. */
int transport_tcp_recv(transport_sock_t sock, void *buf, size_t size);

/* TCP: accept. Returns new client sock or TRANSPORT_INVALID_SOCK. */
transport_sock_t transport_tcp_accept(transport_sock_t listen_sock);

/* TCP: disable Nagle algorithm on sock to reduce streaming latency. */
void transport_tcp_set_nodelay(transport_sock_t sock);

/* UDP: send packet (may fragment). addr/addr_len for sendto. Returns 0 on success. */
int transport_udp_send(transport_sock_t sock, const void *data, size_t size,
		      const struct sockaddr *addr, socklen_t addr_len);

/* Return codes for transport_udp_recv_ex */
#define TRANSPORT_UDP_OK      0
#define TRANSPORT_UDP_TIMEOUT 1   /* select() timed out, socket still valid */
#define TRANSPORT_UDP_ERROR   (-1) /* socket error, caller should reopen */

/* UDP: recv one full packet (reassembles fragments) with optional per-channel stats.
 * Returns TRANSPORT_UDP_OK, TRANSPORT_UDP_TIMEOUT, or TRANSPORT_UDP_ERROR. */
int transport_udp_recv_ex(transport_sock_t sock, void *buf, size_t buf_size,
			  unsigned int timeout_ms, transport_udp_stats_t *stats);

/* UDP: recv one full packet (reassembles fragments). Timeout in ms. Returns 0 on success, -1 on timeout/error. */
int transport_udp_recv(transport_sock_t sock, void *buf, size_t buf_size, unsigned int timeout_ms);

#endif /* _TRANSPORT_H_ */
