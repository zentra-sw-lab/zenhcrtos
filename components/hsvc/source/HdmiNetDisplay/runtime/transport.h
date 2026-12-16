#ifndef _HSVC_HND_TRANSPORT_H_
#define _HSVC_HND_TRANSPORT_H_

#include "common.h"
#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>
#include <netinet/in.h>

typedef int hsvc_hnd_transport_sock_t;
typedef struct hsvc_hnd_transport_kcp_ctx hsvc_hnd_transport_kcp_ctx_t;

#define HSVC_HND_TRANSPORT_INVALID_SOCK  (-1)

typedef struct hsvc_hnd_transport_udp_stats {
	unsigned int timeout_cnt;
	unsigned int recv_cnt;
	unsigned int drop_incomplete_cnt;
} hsvc_hnd_transport_udp_stats_t;

hsvc_hnd_transport_sock_t hsvc_hnd_transport_socket_create(uint16_t port, int is_udp);

hsvc_hnd_transport_sock_t hsvc_hnd_transport_listen_create(uint16_t port);

void hsvc_hnd_transport_socket_close(hsvc_hnd_transport_sock_t *sock);

int hsvc_hnd_transport_tcp_send(hsvc_hnd_transport_sock_t sock, const void *data, size_t size);

int hsvc_hnd_transport_tcp_send2(hsvc_hnd_transport_sock_t sock,
			const void *hdr, size_t hdr_size,
			const void *payload, size_t payload_size);

int hsvc_hnd_transport_tcp_recv(hsvc_hnd_transport_sock_t sock, void *buf, size_t size);

hsvc_hnd_transport_sock_t hsvc_hnd_transport_tcp_accept(hsvc_hnd_transport_sock_t listen_sock);

void hsvc_hnd_transport_tcp_set_nodelay(hsvc_hnd_transport_sock_t sock);

int hsvc_hnd_transport_udp_send(hsvc_hnd_transport_sock_t sock, const void *data, size_t size,
		      const struct sockaddr *addr, socklen_t addr_len);

#define HSVC_HND_TRANSPORT_UDP_OK      0
#define HSVC_HND_TRANSPORT_UDP_TIMEOUT 1
#define HSVC_HND_TRANSPORT_UDP_ERROR   (-1)

int hsvc_hnd_transport_udp_recv_ex(hsvc_hnd_transport_sock_t sock, void *buf, size_t buf_size,
			  unsigned int timeout_ms, hsvc_hnd_transport_udp_stats_t *stats);

int hsvc_hnd_transport_udp_recv(hsvc_hnd_transport_sock_t sock, void *buf, size_t buf_size, unsigned int timeout_ms);

void hsvc_hnd_transport_udp_reassembly_cleanup(hsvc_hnd_transport_sock_t sock);

typedef struct hsvc_hnd_transport_kcp_stats {
	unsigned int timeout_cnt;
	unsigned int recv_cnt;
	unsigned int retrans_cnt;
	unsigned int waitsnd;
	unsigned int last_rtt;
} hsvc_hnd_transport_kcp_stats_t;

typedef enum hsvc_hnd_transport_kcp_channel {
	HSVC_HND_TRANSPORT_KCP_CHANNEL_AUDIO = 0,
	HSVC_HND_TRANSPORT_KCP_CHANNEL_VIDEO = 1,
} hsvc_hnd_transport_kcp_channel_t;

typedef struct hsvc_hnd_transport_kcp_tune {
	uint32_t mtu;
	uint32_t snd_wnd;
	uint32_t rcv_wnd;
	uint32_t nodelay;
	uint32_t interval;
	uint32_t resend;
	uint32_t nc;
	uint32_t soft_limit;
	uint32_t hard_limit;
} hsvc_hnd_transport_kcp_tune_t;

typedef struct hsvc_hnd_transport_kcp_health {
	unsigned int waitsnd;
	unsigned int last_rtt;
	unsigned int retrans_cnt;
	unsigned int timeout_cnt;
	unsigned int drop_soft_cnt;
	unsigned int drop_hard_cnt;
	unsigned int send_eagain_streak;
} hsvc_hnd_transport_kcp_health_t;

#define HSVC_HND_TRANSPORT_KCP_OK      0
#define HSVC_HND_TRANSPORT_KCP_TIMEOUT 1
#define HSVC_HND_TRANSPORT_KCP_ERROR   (-1)

hsvc_hnd_transport_kcp_ctx_t *hsvc_hnd_transport_kcp_open(hsvc_hnd_transport_sock_t sock,
			  uint32_t conv, const struct sockaddr *peer_addr,
			  socklen_t peer_addr_len);

hsvc_hnd_transport_kcp_ctx_t *hsvc_hnd_transport_kcp_open_ex(hsvc_hnd_transport_sock_t sock,
			     uint32_t conv, const struct sockaddr *peer_addr,
			     socklen_t peer_addr_len,
			     const hsvc_hnd_transport_kcp_tune_t *tune,
			     hsvc_hnd_transport_kcp_channel_t channel_type,
			     uint32_t session_epoch);

void hsvc_hnd_transport_kcp_close(hsvc_hnd_transport_kcp_ctx_t **ctx);

int hsvc_hnd_transport_kcp_send(hsvc_hnd_transport_kcp_ctx_t *ctx, const void *data, size_t size);

int hsvc_hnd_transport_kcp_recv_ex(hsvc_hnd_transport_kcp_ctx_t *ctx, void *buf, size_t buf_size,
			     unsigned int timeout_ms, size_t *recv_size,
			     hsvc_hnd_transport_kcp_stats_t *stats);

int hsvc_hnd_transport_kcp_get_health(hsvc_hnd_transport_kcp_ctx_t *ctx,
			      hsvc_hnd_transport_kcp_health_t *out);

int hsvc_hnd_transport_kcp_reset(hsvc_hnd_transport_kcp_ctx_t **ctx,
			 hsvc_hnd_transport_sock_t sock,
			 uint32_t conv, const struct sockaddr *peer_addr,
			 socklen_t peer_addr_len,
			 const hsvc_hnd_transport_kcp_tune_t *tune,
			 hsvc_hnd_transport_kcp_channel_t channel_type,
			 uint32_t session_epoch);

#endif /* _HSVC_HND_TRANSPORT_H_ */
