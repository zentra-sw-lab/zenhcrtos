/**
 * transport.c - Socket abstraction for HDMI wireless (TCP/UDP)
 */
#include "transport.h"
#include "common.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/time.h>
#include <sys/select.h>
#include <sys/uio.h>
#include <netinet/tcp.h>
#include "third_party/kcp/ikcp.h"

#define LISTEN_QUEUE_LEN  20
#define KEEPALIVE_IDLE_SEC  60
#define KEEPALIVE_INTVL_SEC 2
#define KEEPALIVE_CNT       3

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

hsvc_hnd_transport_sock_t hsvc_hnd_transport_socket_create(uint16_t port, int is_udp)
{
	int fd;
	struct sockaddr_in addr;
	int opt = 1;

	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	addr.sin_port = htons(port);

	fd = socket(AF_INET, is_udp ? SOCK_DGRAM : SOCK_STREAM, 0);
	if (fd < 0) {
		perror("transport: socket");
		return HSVC_HND_TRANSPORT_INVALID_SOCK;
	}

	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
	if (is_udp) {
		opt = 1;
		setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &opt, sizeof(opt));
	}

	opt = 4 * 1024 * 1024;
	setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &opt, sizeof(opt));

	if (port != 0) {
		setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &opt, sizeof(opt));
		if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
			perror("transport: bind");
			close(fd);
			return HSVC_HND_TRANSPORT_INVALID_SOCK;
		}
	}

	return fd;
}

hsvc_hnd_transport_sock_t hsvc_hnd_transport_listen_create(uint16_t port)
{
	int fd;
	struct sockaddr_in addr;
	int opt = 1;

	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	addr.sin_port = htons(port);

	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) {
		perror("transport: socket");
		return HSVC_HND_TRANSPORT_INVALID_SOCK;
	}

	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

	opt = 8 * 1024 * 1024;
	setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &opt, sizeof(opt));

	opt = 1;
	setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt));
#ifdef TCP_KEEPIDLE
	opt = KEEPALIVE_IDLE_SEC;
	setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &opt, sizeof(opt));
#endif
#ifdef TCP_KEEPINTVL
	opt = KEEPALIVE_INTVL_SEC;
	setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &opt, sizeof(opt));
#endif
#ifdef TCP_KEEPCNT
	opt = KEEPALIVE_CNT;
	setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &opt, sizeof(opt));
#endif

	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
		perror("transport: bind");
		close(fd);
		return HSVC_HND_TRANSPORT_INVALID_SOCK;
	}

	if (listen(fd, LISTEN_QUEUE_LEN) != 0) {
		perror("transport: listen");
		close(fd);
		return HSVC_HND_TRANSPORT_INVALID_SOCK;
	}

	return fd;
}

/* Set TCP_NODELAY on an accepted/connected TCP socket to disable Nagle
 * algorithm and reduce latency for real-time streaming. */
void hsvc_hnd_transport_tcp_set_nodelay(hsvc_hnd_transport_sock_t sock)
{
	int flag = 1;
	setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
}

void hsvc_hnd_transport_socket_close(hsvc_hnd_transport_sock_t *sock)
{
	if (sock && *sock >= 0) {
		close(*sock);
		*sock = HSVC_HND_TRANSPORT_INVALID_SOCK;
	}
}

int hsvc_hnd_transport_tcp_send(hsvc_hnd_transport_sock_t sock, const void *data, size_t size)
{
	const uint8_t *p = data;
	size_t remain = size;
	ssize_t n;

	while (remain > 0) {
		n = send(sock, p, remain, MSG_NOSIGNAL);
		if (n <= 0) {
			if (errno == EINTR) {
				continue;
			}
			return -1;
		}
		p += n;
		remain -= n;
	}
	return 0;
}

int hsvc_hnd_transport_tcp_send2(hsvc_hnd_transport_sock_t sock,
			const void *hdr, size_t hdr_size,
			const void *payload, size_t payload_size)
{
	struct iovec iov[2];
	struct msghdr msg;
	size_t total = hdr_size + payload_size;
	ssize_t n;

	iov[0].iov_base = (void *)hdr;
	iov[0].iov_len  = hdr_size;
	iov[1].iov_base = (void *)payload;
	iov[1].iov_len  = payload_size;

	while (total > 0) {
		memset(&msg, 0, sizeof(msg));
		msg.msg_iov = iov;
		msg.msg_iovlen = 2;
		n = sendmsg(sock, &msg, MSG_NOSIGNAL);
		if (n <= 0) {
			if (errno == EINTR) {
				continue;
			}
			return -1;
		}
		total -= (size_t)n;
		/* Advance iov pointers for partial writes */
		if (total > 0) {
			size_t done = (size_t)n;
			if (done >= iov[0].iov_len) {
				done -= iov[0].iov_len;
				iov[0].iov_len = 0;
				iov[1].iov_base = (uint8_t *)iov[1].iov_base + done;
				iov[1].iov_len  -= done;
			} else {
				iov[0].iov_base = (uint8_t *)iov[0].iov_base + done;
				iov[0].iov_len  -= done;
			}
		}
	}
	return 0;
}

int hsvc_hnd_transport_tcp_recv(hsvc_hnd_transport_sock_t sock, void *buf, size_t size)
{
	uint8_t *p = buf;
	size_t remain = size;
	ssize_t n;
	size_t chunk;

	while (remain > 0) {
		chunk = remain > 0x8000 ? 0x8000 : remain;
		n = recv(sock, p, chunk, 0);
		if (n <= 0)
			return -1;
		p += n;
		remain -= n;
	}
	return 0;
}

hsvc_hnd_transport_sock_t hsvc_hnd_transport_tcp_accept(hsvc_hnd_transport_sock_t listen_sock)
{
	return accept(listen_sock, NULL, NULL);
}

#include "hnd_crc32.h"

#define UDP_RECV_TIMEOUT_MS  500

static uint64_t hsvc_hnd_get_time_ms(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)(tv.tv_usec / 1000);
}

int hsvc_hnd_transport_udp_send(hsvc_hnd_transport_sock_t sock, const void *data, size_t size,
		       const struct sockaddr *addr, socklen_t addr_len)
{
	static volatile uint32_t s_frame_seq_atomic = 0;
	const uint8_t *payload = data;
	uint8_t packet[HSVC_HND_UDP_SEG_LENGTH];
	hsvc_hnd_udp_header_t *hdr = (hsvc_hnd_udp_header_t *)packet;
	size_t remain = size;
	size_t payload_len;
	size_t seg_nums;
	uint16_t frame_seq;
	ssize_t n;

	if (sock < 0 || data == NULL || size == 0 || addr == NULL)
		return -1;

	frame_seq = (uint16_t)(__sync_fetch_and_add(&s_frame_seq_atomic, 1) & 0xFFFF);

	seg_nums = (size + HSVC_HND_UDP_MAX_PAYLOAD_LEN - 1) / HSVC_HND_UDP_MAX_PAYLOAD_LEN;
	for (uint32_t seg = 0; seg < seg_nums; seg++) {
		payload_len = remain > HSVC_HND_UDP_MAX_PAYLOAD_LEN ? HSVC_HND_UDP_MAX_PAYLOAD_LEN : remain;
		hdr->magic    = 0xdeadbeef;
		hdr->seg_id   = ((uint32_t)frame_seq << 16) | seg;
		hdr->seg_nums = seg_nums;
		hdr->seg_len  = sizeof(*hdr) + payload_len;
		hdr->crc_val  = crc32(0, (uint8_t *)hdr, sizeof(*hdr) - sizeof(uint32_t));

		memcpy(packet + sizeof(*hdr), payload, payload_len);
		do {
			n = sendto(sock, packet, hdr->seg_len, 0, addr, addr_len);
			if (n == (ssize_t)hdr->seg_len)
				break;
			if (n < 0 && errno == EINTR) {
				continue;
			}
			return -1;
		} while (1);

		payload += payload_len;
		remain -= payload_len;
	}

	return 0;
}

#define HSVC_HND_REASSEMBLY_WINDOW 2
#define HSVC_HND_REASSEMBLY_CTX_NUM 4

typedef struct hsvc_hnd_reassembly_slot {
	int in_use;
	uint16_t frame_seq;
	uint32_t expected_seg_nums;
	uint32_t seg_recv_cnt;
	int32_t max_seg_idx_seen;
	uint64_t frame_start_ms;
	size_t frame_data_len;
	uint8_t seg_bitmap[UINT16_MAX / 8 + 1];
	uint8_t *frame_buf;
} hsvc_hnd_reassembly_slot_t;

typedef struct hsvc_hnd_reassembly_ctx {
	int in_use;
	hsvc_hnd_transport_sock_t sock;
	size_t max_frame_len;
	size_t slot_buf_size;
	unsigned int drop_incomplete_local_cnt;
	unsigned int disorder_local_cnt;
	hsvc_hnd_reassembly_slot_t slots[HSVC_HND_REASSEMBLY_WINDOW];
} hsvc_hnd_reassembly_ctx_t;

static hsvc_hnd_reassembly_ctx_t s_reassembly_ctx[HSVC_HND_REASSEMBLY_CTX_NUM];
static uint64_t s_reassembly_err_last_log_ms;
static unsigned int s_reassembly_err_suppressed;

static size_t hsvc_hnd_reassembly_slot_buf_size(size_t recv_buf_size)
{
	if (recv_buf_size > HSVC_HND_REASSEMBLY_MAX_FRAME_SIZE)
		return HSVC_HND_REASSEMBLY_MAX_FRAME_SIZE;
	return recv_buf_size;
}

static void hsvc_hnd_reassembly_slot_reset(hsvc_hnd_reassembly_slot_t *slot)
{
	slot->in_use = 0;
	slot->expected_seg_nums = 0;
	slot->seg_recv_cnt = 0;
	slot->max_seg_idx_seen = -1;
	slot->frame_data_len = 0;
	memset(slot->seg_bitmap, 0, sizeof(slot->seg_bitmap));
}

static void hsvc_hnd_reassembly_log_err(const char *fmt, ...)
{
	uint64_t now_ms = hsvc_hnd_get_time_ms();

	if (s_reassembly_err_last_log_ms != 0 &&
	    now_ms - s_reassembly_err_last_log_ms < 1000)
		s_reassembly_err_suppressed++;
	else {
		if (s_reassembly_err_suppressed > 0) {
			printf("[sink][err] udp reassembly: suppressed %u similar errors\n",
			       s_reassembly_err_suppressed);
			s_reassembly_err_suppressed = 0;
		}
		va_list ap;

		va_start(ap, fmt);
		vprintf(fmt, ap);
		va_end(ap);
		fflush(stdout);
		s_reassembly_err_last_log_ms = now_ms;
	}
}

static void hsvc_hnd_reassembly_ctx_release(hsvc_hnd_reassembly_ctx_t *ctx)
{
	if (!ctx)
		return;

	for (int j = 0; j < HSVC_HND_REASSEMBLY_WINDOW; j++) {
		free(ctx->slots[j].frame_buf);
		ctx->slots[j].frame_buf = NULL;
		hsvc_hnd_reassembly_slot_reset(&ctx->slots[j]);
	}
	memset(ctx, 0, sizeof(*ctx));
}

static void hsvc_hnd_reassembly_evict_oldest(void)
{
	int evict_idx = -1;
	uint64_t oldest_ms = UINT64_MAX;

	for (int i = 0; i < HSVC_HND_REASSEMBLY_CTX_NUM; i++) {
		uint64_t slot_ms = UINT64_MAX;
		hsvc_hnd_reassembly_ctx_t *ctx = &s_reassembly_ctx[i];

		if (!ctx->in_use)
			continue;
		for (int j = 0; j < HSVC_HND_REASSEMBLY_WINDOW; j++) {
			if (ctx->slots[j].in_use && ctx->slots[j].frame_start_ms < slot_ms)
				slot_ms = ctx->slots[j].frame_start_ms;
		}
		if (slot_ms < oldest_ms) {
			oldest_ms = slot_ms;
			evict_idx = i;
		}
	}

	if (evict_idx < 0) {
		for (int i = 0; i < HSVC_HND_REASSEMBLY_CTX_NUM; i++) {
			if (s_reassembly_ctx[i].in_use) {
				evict_idx = i;
				break;
			}
		}
	}

	if (evict_idx >= 0) {
		printf("[sink] udp reassembly evict ctx sock=%d (pool full)\n",
		       s_reassembly_ctx[evict_idx].sock);
		fflush(stdout);
		hsvc_hnd_reassembly_ctx_release(&s_reassembly_ctx[evict_idx]);
	}
}

static hsvc_hnd_reassembly_ctx_t *hsvc_hnd_reassembly_ctx_get(hsvc_hnd_transport_sock_t sock, size_t buf_size)
{
	hsvc_hnd_reassembly_ctx_t *empty_ctx = NULL;
	size_t slot_buf_size = hsvc_hnd_reassembly_slot_buf_size(buf_size);

	for (int i = 0; i < HSVC_HND_REASSEMBLY_CTX_NUM; i++) {
		if (s_reassembly_ctx[i].in_use && s_reassembly_ctx[i].sock == sock) {
			hsvc_hnd_reassembly_ctx_t *ctx = &s_reassembly_ctx[i];

			if (ctx->max_frame_len != buf_size || ctx->slot_buf_size != slot_buf_size) {
				for (int j = 0; j < HSVC_HND_REASSEMBLY_WINDOW; j++) {
					uint8_t *new_buf = realloc(ctx->slots[j].frame_buf, slot_buf_size);

					if (!new_buf) {
						hsvc_hnd_reassembly_log_err(
							"[sink][err] udp reassembly realloc failed (sock=%d, old_slot=%lu, new_slot=%lu, recv=%lu, slot=%d)\n",
							sock,
							(unsigned long)ctx->slot_buf_size,
							(unsigned long)slot_buf_size,
							(unsigned long)buf_size,
							j);
						return NULL;
					}
					ctx->slots[j].frame_buf = new_buf;
					hsvc_hnd_reassembly_slot_reset(&ctx->slots[j]);
				}
				ctx->max_frame_len = buf_size;
				ctx->slot_buf_size = slot_buf_size;
				printf("[sink] udp reassembly resize (sock=%d, slot_buf=%lu, recv_buf=%lu)\n",
				       sock, (unsigned long)slot_buf_size, (unsigned long)buf_size);
				fflush(stdout);
			}
			return ctx;
		}
		if (!s_reassembly_ctx[i].in_use && empty_ctx == NULL)
			empty_ctx = &s_reassembly_ctx[i];
	}

	if (!empty_ctx) {
		hsvc_hnd_reassembly_evict_oldest();
		for (int i = 0; i < HSVC_HND_REASSEMBLY_CTX_NUM; i++) {
			if (!s_reassembly_ctx[i].in_use && empty_ctx == NULL)
				empty_ctx = &s_reassembly_ctx[i];
		}
	}

	if (!empty_ctx) {
		hsvc_hnd_reassembly_log_err(
			"[sink][err] udp reassembly ctx full (sock=%d, max_ctx=%d)\n",
			sock, HSVC_HND_REASSEMBLY_CTX_NUM);
		return NULL;
	}

	memset(empty_ctx, 0, sizeof(*empty_ctx));
	empty_ctx->in_use = 1;
	empty_ctx->sock = sock;
	empty_ctx->max_frame_len = buf_size;
	empty_ctx->slot_buf_size = slot_buf_size;
	for (int j = 0; j < HSVC_HND_REASSEMBLY_WINDOW; j++) {
		empty_ctx->slots[j].frame_buf = malloc(slot_buf_size);
		if (!empty_ctx->slots[j].frame_buf) {
			hsvc_hnd_reassembly_log_err(
				"[sink][err] udp reassembly malloc failed (sock=%d, slot_buf=%lu, recv_buf=%lu, slot=%d)\n",
				sock, (unsigned long)slot_buf_size, (unsigned long)buf_size, j);
			hsvc_hnd_reassembly_ctx_release(empty_ctx);
			return NULL;
		}
		hsvc_hnd_reassembly_slot_reset(&empty_ctx->slots[j]);
	}
	return empty_ctx;
}

void hsvc_hnd_transport_udp_reassembly_cleanup(hsvc_hnd_transport_sock_t sock)
{
	for (int i = 0; i < HSVC_HND_REASSEMBLY_CTX_NUM; i++) {
		if (!s_reassembly_ctx[i].in_use)
			continue;
		if (sock >= 0 && s_reassembly_ctx[i].sock != sock)
			continue;
		hsvc_hnd_reassembly_ctx_release(&s_reassembly_ctx[i]);
	}
}

int hsvc_hnd_transport_udp_recv_ex(hsvc_hnd_transport_sock_t sock, void *buf, size_t buf_size,
			  unsigned int timeout_ms, hsvc_hnd_transport_udp_stats_t *stats)
{
	uint8_t packet[1500];
	hsvc_hnd_udp_header_t *hdr = (hsvc_hnd_udp_header_t *)packet;
	uint8_t *payload = packet + sizeof(hsvc_hnd_udp_header_t);
	hsvc_hnd_reassembly_ctx_t *ctx;
	ssize_t n;
	size_t packet_size;
	size_t payload_len;
	size_t frame_offset;
	fd_set rfds;
	struct timeval tv;

	ctx = hsvc_hnd_reassembly_ctx_get(sock, buf_size);
	if (!ctx) {
		hsvc_hnd_reassembly_log_err(
			"[sink][err] udp reassembly ctx unavailable (sock=%d, recv_buf=%lu)\n",
			sock, (unsigned long)buf_size);
		return HSVC_HND_TRANSPORT_UDP_ERROR;
	}

	while (1) {
		unsigned int select_wait_ms = timeout_ms;
		uint64_t now_ms = hsvc_hnd_get_time_ms();
		int found_active = 0;
		int slot_idx = -1;
		uint16_t pkt_frame_seq;
		uint16_t pkt_seg_idx;
		uint32_t pkt_seg_nums;

		for (int i = 0; i < HSVC_HND_REASSEMBLY_WINDOW; i++) {
			uint64_t elapsed_ms;
			uint64_t remain_ms;
			unsigned int drop_cnt;
			uint32_t missing_cnt;
			hsvc_hnd_reassembly_slot_t *slot = &ctx->slots[i];

			if (!slot->in_use)
				continue;

			found_active = 1;
			elapsed_ms = now_ms - slot->frame_start_ms;
			if (elapsed_ms >= timeout_ms) {
				missing_cnt = slot->expected_seg_nums - slot->seg_recv_cnt;
				if (stats) {
					stats->drop_incomplete_cnt++;
					drop_cnt = stats->drop_incomplete_cnt;
				} else {
					ctx->drop_incomplete_local_cnt++;
					drop_cnt = ctx->drop_incomplete_local_cnt;
				}
				if (drop_cnt <= 3 || (drop_cnt % 50) == 0) {
					printf("[sink] udp_recv drop incomplete frame #%u (seq=%u, got=%u/%u, missing=%u)\n",
					       drop_cnt,
					       (unsigned int)slot->frame_seq,
					       slot->seg_recv_cnt,
					       slot->expected_seg_nums,
					       missing_cnt);
					fflush(stdout);
				}
				hsvc_hnd_reassembly_slot_reset(slot);
				continue;
			}

			remain_ms = (uint64_t)timeout_ms - elapsed_ms;
			if (remain_ms < select_wait_ms)
				select_wait_ms = (unsigned int)remain_ms;
		}

		if (!found_active)
			select_wait_ms = timeout_ms;

		FD_ZERO(&rfds);
		FD_SET(sock, &rfds);
		tv.tv_sec = select_wait_ms / 1000;
		tv.tv_usec = (select_wait_ms % 1000) * 1000;

		int sel_ret = select(sock + 1, &rfds, NULL, NULL, &tv);
		if (sel_ret < 0) {
			if (errno == EINTR)
				continue;
			return HSVC_HND_TRANSPORT_UDP_ERROR;
		}
		if (sel_ret == 0) {
			if (stats) {
				stats->timeout_cnt++;
// 				if (stats->timeout_cnt <= 3 || (stats->timeout_cnt % 50) == 0) {
// ``					printf("[sink] udp_recv timeout #%u (sock=%d)\n",
// 					       stats->timeout_cnt, sock);
// 				}
			}
			return HSVC_HND_TRANSPORT_UDP_TIMEOUT;
		}

		n = recvfrom(sock, packet, sizeof(packet), 0, NULL, NULL);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			if (errno == EAGAIN || errno == EWOULDBLOCK)
				return HSVC_HND_TRANSPORT_UDP_TIMEOUT;
			return HSVC_HND_TRANSPORT_UDP_ERROR;
		}
		packet_size = (size_t)n;

		if (hdr->magic != 0xdeadbeef)
			continue;
		if (packet_size < sizeof(hsvc_hnd_udp_header_t) || hdr->seg_len != packet_size)
			continue;
		if (crc32(0, (uint8_t *)hdr, sizeof(hsvc_hnd_udp_header_t) - sizeof(uint32_t)) != hdr->crc_val)
			continue;

		pkt_frame_seq = (uint16_t)(hdr->seg_id >> 16);
		pkt_seg_idx   = (uint16_t)(hdr->seg_id & 0xFFFF);
		pkt_seg_nums  = hdr->seg_nums;
		if (pkt_seg_nums == 0 || pkt_seg_idx >= pkt_seg_nums)
			continue;

		for (int i = 0; i < HSVC_HND_REASSEMBLY_WINDOW; i++) {
			if (ctx->slots[i].in_use && ctx->slots[i].frame_seq == pkt_frame_seq) {
				slot_idx = i;
				break;
			}
		}
		if (slot_idx < 0) {
			for (int i = 0; i < HSVC_HND_REASSEMBLY_WINDOW; i++) {
				if (!ctx->slots[i].in_use) {
					slot_idx = i;
					break;
				}
			}
		}
		if (slot_idx < 0) {
			int evict_idx = 0;
			for (int i = 1; i < HSVC_HND_REASSEMBLY_WINDOW; i++) {
				if (ctx->slots[i].frame_start_ms < ctx->slots[evict_idx].frame_start_ms)
					evict_idx = i;
			}
			if (ctx->slots[evict_idx].in_use &&
			    ctx->slots[evict_idx].seg_recv_cnt != ctx->slots[evict_idx].expected_seg_nums) {
				unsigned int drop_cnt;
				uint32_t missing_cnt = ctx->slots[evict_idx].expected_seg_nums - ctx->slots[evict_idx].seg_recv_cnt;
				if (stats) {
					stats->drop_incomplete_cnt++;
					drop_cnt = stats->drop_incomplete_cnt;
				} else {
					ctx->drop_incomplete_local_cnt++;
					drop_cnt = ctx->drop_incomplete_local_cnt;
				}
				if (drop_cnt <= 3 || (drop_cnt % 50) == 0) {
					printf("[sink] udp_recv drop incomplete frame #%u on window eviction (seq=%u, got=%u/%u, missing=%u)\n",
					       drop_cnt,
					       (unsigned int)ctx->slots[evict_idx].frame_seq,
					       ctx->slots[evict_idx].seg_recv_cnt,
					       ctx->slots[evict_idx].expected_seg_nums,
					       missing_cnt);
					fflush(stdout);
				}
			}
			hsvc_hnd_reassembly_slot_reset(&ctx->slots[evict_idx]);
			slot_idx = evict_idx;
		}

		if (!ctx->slots[slot_idx].in_use) {
			ctx->slots[slot_idx].in_use = 1;
			ctx->slots[slot_idx].frame_seq = pkt_frame_seq;
			ctx->slots[slot_idx].expected_seg_nums = pkt_seg_nums;
			ctx->slots[slot_idx].seg_recv_cnt = 0;
			ctx->slots[slot_idx].max_seg_idx_seen = -1;
			ctx->slots[slot_idx].frame_start_ms = now_ms;
			ctx->slots[slot_idx].frame_data_len = 0;
			memset(ctx->slots[slot_idx].seg_bitmap, 0, sizeof(ctx->slots[slot_idx].seg_bitmap));
		} else if (pkt_seg_nums != ctx->slots[slot_idx].expected_seg_nums) {
			printf("[sink][err] udp mixed seg_nums in same frame (sock=%d, seq=%u, old=%u, new=%u)\n",
			       sock,
			       (unsigned int)pkt_frame_seq,
			       ctx->slots[slot_idx].expected_seg_nums,
			       pkt_seg_nums);
			fflush(stdout);
			continue;
		}

		payload_len  = packet_size - sizeof(hsvc_hnd_udp_header_t);
		frame_offset = (size_t)pkt_seg_idx * HSVC_HND_UDP_MAX_PAYLOAD_LEN;
		if (frame_offset + payload_len > ctx->slot_buf_size ||
		    frame_offset + payload_len > ctx->max_frame_len) {
			hsvc_hnd_reassembly_log_err(
				"[sink][err] udp frame overflow (sock=%d, seq=%u, seg=%u, off=%lu, len=%lu, slot_cap=%lu, recv=%lu)\n",
				sock,
				(unsigned int)pkt_frame_seq,
				(unsigned int)pkt_seg_idx,
				(unsigned long)frame_offset,
				(unsigned long)payload_len,
				(unsigned long)ctx->slot_buf_size,
				(unsigned long)ctx->max_frame_len);
			return HSVC_HND_TRANSPORT_UDP_ERROR;
		}

		memcpy(ctx->slots[slot_idx].frame_buf + frame_offset, payload, payload_len);
		{
			uint32_t bit_idx = pkt_seg_idx;
			uint8_t mask = (uint8_t)(1u << (bit_idx & 7));
			uint8_t *bit_slot = &ctx->slots[slot_idx].seg_bitmap[bit_idx >> 3];
			int32_t max_seg_idx_seen = ctx->slots[slot_idx].max_seg_idx_seen;
			if ((*bit_slot & mask) == 0) {
				if (max_seg_idx_seen >= 0 && (int32_t)pkt_seg_idx < max_seg_idx_seen) {
					ctx->disorder_local_cnt++;
					if (ctx->disorder_local_cnt <= 3 || (ctx->disorder_local_cnt % 100) == 0) {
						printf("[sink] udp_recv disorder #%u (seq=%u, seg=%u, max_seen=%d)\n",
						       ctx->disorder_local_cnt,
						       (unsigned int)pkt_frame_seq,
						       (unsigned int)pkt_seg_idx,
						       max_seg_idx_seen);
						fflush(stdout);
					}
				} else if (max_seg_idx_seen >= 0 && (int32_t)pkt_seg_idx > (max_seg_idx_seen + 1)) {
					ctx->disorder_local_cnt++;
					if (ctx->disorder_local_cnt <= 3 || (ctx->disorder_local_cnt % 100) == 0) {
						printf("[sink] udp_recv seg gap #%u (seq=%u, expect_next=%d, got=%u)\n",
						       ctx->disorder_local_cnt,
						       (unsigned int)pkt_frame_seq,
						       max_seg_idx_seen + 1,
						       (unsigned int)pkt_seg_idx);
						fflush(stdout);
					}
				}
				*bit_slot |= mask;
				ctx->slots[slot_idx].seg_recv_cnt++;
				if ((int32_t)pkt_seg_idx > max_seg_idx_seen)
					ctx->slots[slot_idx].max_seg_idx_seen = (int32_t)pkt_seg_idx;
				if (frame_offset + payload_len > ctx->slots[slot_idx].frame_data_len)
					ctx->slots[slot_idx].frame_data_len = frame_offset + payload_len;
			}
		}

		if (ctx->slots[slot_idx].seg_recv_cnt == ctx->slots[slot_idx].expected_seg_nums) {
			if (stats) {
				stats->recv_cnt++;
				if (stats->recv_cnt <= 3 || (stats->recv_cnt % 100) == 0) {
					// printf("[sink] udp_recv ok #%u (seg_nums=%lu)\n",
					//        stats->recv_cnt,
					//        (unsigned long)ctx->slots[slot_idx].expected_seg_nums);
					// fflush(stdout);
				}
			}
			if (ctx->slots[slot_idx].frame_data_len > buf_size) {
				hsvc_hnd_reassembly_log_err(
					"[sink][err] udp assembled frame too large (sock=%d, len=%lu, recv=%lu)\n",
					sock,
					(unsigned long)ctx->slots[slot_idx].frame_data_len,
					(unsigned long)buf_size);
				hsvc_hnd_reassembly_slot_reset(&ctx->slots[slot_idx]);
				continue;
			}
			memcpy(buf, ctx->slots[slot_idx].frame_buf, ctx->slots[slot_idx].frame_data_len);

			/* Keep completed frame, drop stale incomplete frames from previous rounds. */
			for (int i = 0; i < HSVC_HND_REASSEMBLY_WINDOW; i++) {
				if (i == slot_idx || !ctx->slots[i].in_use)
					continue;
				if (ctx->slots[i].seg_recv_cnt < ctx->slots[i].expected_seg_nums) {
					unsigned int drop_cnt;
					uint32_t missing_cnt = ctx->slots[i].expected_seg_nums - ctx->slots[i].seg_recv_cnt;
					if (stats) {
						stats->drop_incomplete_cnt++;
						drop_cnt = stats->drop_incomplete_cnt;
					} else {
						ctx->drop_incomplete_local_cnt++;
						drop_cnt = ctx->drop_incomplete_local_cnt;
					}
					if (drop_cnt <= 3 || (drop_cnt % 50) == 0) {
						printf("[sink] udp_recv drop incomplete frame #%u on complete return (seq=%u, got=%u/%u, missing=%u)\n",
						       drop_cnt,
						       (unsigned int)ctx->slots[i].frame_seq,
						       ctx->slots[i].seg_recv_cnt,
						       ctx->slots[i].expected_seg_nums,
						       missing_cnt);
						fflush(stdout);
					}
					hsvc_hnd_reassembly_slot_reset(&ctx->slots[i]);
				}
			}

			hsvc_hnd_reassembly_slot_reset(&ctx->slots[slot_idx]);
			return HSVC_HND_TRANSPORT_UDP_OK;
		}
	}
}

/* Returns 0 on success (HSVC_HND_TRANSPORT_UDP_OK), non-zero on timeout or error. */
int hsvc_hnd_transport_udp_recv(hsvc_hnd_transport_sock_t sock, void *buf, size_t buf_size, unsigned int timeout_ms)
{
	return hsvc_hnd_transport_udp_recv_ex(sock, buf, buf_size, timeout_ms, NULL);
}

struct hsvc_hnd_transport_kcp_ctx {
	hsvc_hnd_transport_sock_t sock;
	uint32_t conv;
	uint32_t session_epoch;
	hsvc_hnd_transport_kcp_channel_t channel_type;
	struct sockaddr_storage peer_addr;
	socklen_t peer_addr_len;
	int peer_valid;
	ikcpcb *kcp;
	uint32_t last_xmit;
	unsigned int send_eagain_streak;
	unsigned int backpressure_drop_cnt;
	unsigned int backpressure_drop_soft_cnt;
	unsigned int backpressure_drop_hard_cnt;
	unsigned int backpressure_soft_streak;
	unsigned int backpressure_hard_streak;
	unsigned int timeout_cnt;
	unsigned int retrans_cnt;
	unsigned int backlog_soft_limit;
	unsigned int backlog_hard_limit;
	uint64_t backpressure_last_log_ms;
};

#define HSVC_HND_TRANSPORT_KCP_EAGAIN_REOPEN_STREAK  8
#define HSVC_HND_TRANSPORT_KCP_FAST_RETRY_US         1000
#define HSVC_HND_TRANSPORT_KCP_MAX_SEND_RETRY        4
#define HSVC_HND_TRANSPORT_KCP_MAX_BACKLOG_FRAGS     256
#define HSVC_HND_TRANSPORT_KCP_DEFAULT_MTU           1472
#define HSVC_HND_TRANSPORT_KCP_DEFAULT_SND_WND       1024
#define HSVC_HND_TRANSPORT_KCP_DEFAULT_RCV_WND       1024
#define HSVC_HND_TRANSPORT_KCP_DEFAULT_NODELAY       1
#define HSVC_HND_TRANSPORT_KCP_DEFAULT_INTERVAL      5
#define HSVC_HND_TRANSPORT_KCP_DEFAULT_RESEND        2
#define HSVC_HND_TRANSPORT_KCP_DEFAULT_NC            1
#define HSVC_HND_TRANSPORT_KCP_SOFT_STUCK_REOPEN_STREAK 400
#define HSVC_HND_TRANSPORT_KCP_HARD_STUCK_REOPEN_STREAK 20
#define HSVC_HND_TRANSPORT_KCP_AUDIO_SOFT_STUCK_REOPEN_STREAK 2000
#define HSVC_HND_TRANSPORT_KCP_AUDIO_HARD_STUCK_REOPEN_STREAK 200

static hsvc_hnd_transport_kcp_tune_t hsvc_hnd_transport_kcp_default_tune(void)
{
	hsvc_hnd_transport_kcp_tune_t tune;

	tune.mtu = HSVC_HND_TRANSPORT_KCP_DEFAULT_MTU;
	tune.snd_wnd = HSVC_HND_TRANSPORT_KCP_DEFAULT_SND_WND;
	tune.rcv_wnd = HSVC_HND_TRANSPORT_KCP_DEFAULT_RCV_WND;
	tune.nodelay = HSVC_HND_TRANSPORT_KCP_DEFAULT_NODELAY;
	tune.interval = HSVC_HND_TRANSPORT_KCP_DEFAULT_INTERVAL;
	tune.resend = HSVC_HND_TRANSPORT_KCP_DEFAULT_RESEND;
	tune.nc = HSVC_HND_TRANSPORT_KCP_DEFAULT_NC;
	tune.soft_limit = HSVC_HND_TRANSPORT_KCP_MAX_BACKLOG_FRAGS * 2U;
	tune.hard_limit = HSVC_HND_TRANSPORT_KCP_MAX_BACKLOG_FRAGS * 4U;
	return tune;
}

static void hsvc_hnd_transport_kcp_apply_tune(hsvc_hnd_transport_kcp_ctx_t *ctx,
					       const hsvc_hnd_transport_kcp_tune_t *tune)
{
	hsvc_hnd_transport_kcp_tune_t local;

	if (!ctx || !ctx->kcp)
		return;
	local = tune ? *tune : hsvc_hnd_transport_kcp_default_tune();
	if (local.mtu == 0)
		local.mtu = HSVC_HND_TRANSPORT_KCP_DEFAULT_MTU;
	if (local.snd_wnd == 0)
		local.snd_wnd = HSVC_HND_TRANSPORT_KCP_DEFAULT_SND_WND;
	if (local.rcv_wnd == 0)
		local.rcv_wnd = HSVC_HND_TRANSPORT_KCP_DEFAULT_RCV_WND;
	ikcp_setmtu(ctx->kcp, (int)local.mtu);
	ikcp_wndsize(ctx->kcp, (int)local.snd_wnd, (int)local.rcv_wnd);
	ikcp_nodelay(ctx->kcp, (int)local.nodelay, (int)local.interval,
		     (int)local.resend, (int)local.nc);
	ctx->backlog_soft_limit = local.soft_limit > 0 ?
		local.soft_limit : HSVC_HND_TRANSPORT_KCP_MAX_BACKLOG_FRAGS;
	ctx->backlog_hard_limit = local.hard_limit > 0 ?
		local.hard_limit : (ctx->backlog_soft_limit * 2U);
	if (ctx->backlog_hard_limit < ctx->backlog_soft_limit)
		ctx->backlog_hard_limit = ctx->backlog_soft_limit;
}

static int hsvc_hnd_transport_sockaddr_match(const struct sockaddr_storage *a,
					     socklen_t a_len,
					     const struct sockaddr_storage *b,
					     socklen_t b_len)
{
	if (!a || !b || a_len != b_len || a->ss_family != b->ss_family)
		return 0;
	return memcmp(a, b, a_len) == 0;
}

static int hsvc_hnd_transport_kcp_output(const char *buf, int len, ikcpcb *kcp, void *user)
{
	hsvc_hnd_transport_kcp_ctx_t *ctx = (hsvc_hnd_transport_kcp_ctx_t *)user;
	ssize_t n;

	(void)kcp;
	if (!ctx || ctx->sock < 0 || !ctx->peer_valid) {
		errno = ENOTCONN;
		return -1;
	}

	do {
		n = sendto(ctx->sock, buf, (size_t)len, 0,
			   (const struct sockaddr *)&ctx->peer_addr, ctx->peer_addr_len);
		if (n == len)
			return 0;
		if (n < 0 && errno == EINTR)
			continue;
		return -1;
	} while (1);
}

/* Source side usually only sends on data socket. To prevent KCP snd queue
 * from filling up, proactively drain incoming ACK packets and feed kcp_input. */
static void hsvc_hnd_transport_kcp_pump_input(hsvc_hnd_transport_kcp_ctx_t *ctx, int max_packets)
{
	uint8_t packet[2048];
	int cnt = 0;

	if (!ctx || !ctx->kcp || ctx->sock < 0 || max_packets <= 0)
		return;

	while (cnt < max_packets) {
		struct sockaddr_storage from_addr;
		socklen_t from_len = sizeof(from_addr);
		ssize_t r;

		r = recvfrom(ctx->sock, packet, sizeof(packet), MSG_DONTWAIT,
			     (struct sockaddr *)&from_addr, &from_len);
		if (r < 0) {
			if (errno == EINTR)
				continue;
			if (errno == EAGAIN || errno == EWOULDBLOCK)
				break;
			break;
		}
		if (r == 0)
			break;

		if (!ctx->peer_valid) {
			ctx->peer_addr = from_addr;
			ctx->peer_addr_len = from_len;
			ctx->peer_valid = 1;
		}
		if (!hsvc_hnd_transport_sockaddr_match(&ctx->peer_addr, ctx->peer_addr_len,
						       &from_addr, from_len)) {
			cnt++;
			continue;
		}
		ikcp_input(ctx->kcp, (const char *)packet, (long)r);
		cnt++;
	}
}

static unsigned int hsvc_hnd_transport_kcp_calc_frag_count(hsvc_hnd_transport_kcp_ctx_t *ctx,
							    size_t size)
{
	if (!ctx || !ctx->kcp || ctx->kcp->mss <= 0 || size == 0)
		return 0;

	return (unsigned int)((size + (size_t)ctx->kcp->mss - 1U) /
			      (size_t)ctx->kcp->mss);
}

static int hsvc_hnd_transport_kcp_check_backpressure(hsvc_hnd_transport_kcp_ctx_t *ctx,
						     size_t size)
{
	unsigned int frame_frags;
	unsigned int waitsnd;
	unsigned int backlog_soft_limit;
	unsigned int backlog_hard_limit;
	int hard_pressure = 0;

	if (!ctx || !ctx->kcp)
		return -1;

	frame_frags = hsvc_hnd_transport_kcp_calc_frag_count(ctx, size);
	waitsnd = (unsigned int)ikcp_waitsnd(ctx->kcp);
	backlog_soft_limit = frame_frags + ctx->backlog_soft_limit;
	if (backlog_soft_limit < frame_frags)
		backlog_soft_limit = frame_frags;
	backlog_hard_limit = frame_frags + ctx->backlog_hard_limit;
	if (backlog_hard_limit < frame_frags)
		backlog_hard_limit = frame_frags;
	hard_pressure = waitsnd >= backlog_hard_limit;

	if (waitsnd >= backlog_soft_limit && waitsnd > 0) {
		uint64_t now_ms = hsvc_hnd_get_time_ms();
		unsigned int soft_reopen_streak = HSVC_HND_TRANSPORT_KCP_SOFT_STUCK_REOPEN_STREAK;
		unsigned int hard_reopen_streak = HSVC_HND_TRANSPORT_KCP_HARD_STUCK_REOPEN_STREAK;

		if (ctx->channel_type == HSVC_HND_TRANSPORT_KCP_CHANNEL_AUDIO) {
			soft_reopen_streak = HSVC_HND_TRANSPORT_KCP_AUDIO_SOFT_STUCK_REOPEN_STREAK;
			hard_reopen_streak = HSVC_HND_TRANSPORT_KCP_AUDIO_HARD_STUCK_REOPEN_STREAK;
		}

		ctx->backpressure_drop_cnt++;
		if (hard_pressure)
			ctx->backpressure_drop_hard_cnt++;
		else
			ctx->backpressure_drop_soft_cnt++;
		if (hard_pressure) {
			ctx->backpressure_hard_streak++;
			ctx->backpressure_soft_streak = 0;
		} else {
			ctx->backpressure_soft_streak++;
			ctx->backpressure_hard_streak = 0;
		}
		if (ctx->backpressure_hard_streak >= hard_reopen_streak ||
		    ctx->backpressure_soft_streak >= soft_reopen_streak) {
			errno = ETIMEDOUT;
			printf("[kcp][transport] backlog stuck, request reopen: sock=%d waitsnd=%u soft_streak=%u hard_streak=%u\n",
			       ctx->sock, waitsnd, ctx->backpressure_soft_streak, ctx->backpressure_hard_streak);
			ctx->backpressure_soft_streak = 0;
			ctx->backpressure_hard_streak = 0;
			return -1;
		}
		errno = EAGAIN;
		if (ctx->backpressure_drop_cnt <= 2 ||
		    (ctx->backpressure_drop_cnt % 100) == 0 ||
		    ctx->backpressure_last_log_ms == 0 ||
		    now_ms - ctx->backpressure_last_log_ms >= 1000ULL) {
			ctx->backpressure_last_log_ms = now_ms;
			printf("[kcp][transport] drop frame on backlog(%s): sock=%d waitsnd=%u frame_frags=%u soft=%u hard=%u xmit=%lu\n",
			       hard_pressure ? "hard" : "soft",
			       ctx->sock, waitsnd, frame_frags, backlog_soft_limit, backlog_hard_limit,
			       (unsigned long)ctx->kcp->xmit);
		}
		return -1;
	}
	ctx->backpressure_soft_streak = 0;
	ctx->backpressure_hard_streak = 0;

	return 0;
}

static int hsvc_hnd_transport_kcp_send_all(hsvc_hnd_transport_kcp_ctx_t *ctx,
					   const uint8_t *data, size_t size)
{
	int retry = 0;
	int rc;

	if (!ctx || !ctx->kcp)
		return -1;

	/* Queue one full application frame in one ikcp_send call.
	 * If queue is full, retry a bounded number of times then return EAGAIN
	 * so upper layer can drop this whole frame (no partial frame committed). */
	while (1) {
		hsvc_hnd_transport_kcp_pump_input(ctx, 16);
		rc = ikcp_send(ctx->kcp, (const char *)data, (int)size);
		if (rc >= 0)
			return 0;
		if (rc == -2) {
			ikcp_update(ctx->kcp, (IUINT32)hsvc_hnd_get_time_ms());
			ikcp_flush(ctx->kcp);
			hsvc_hnd_transport_kcp_pump_input(ctx, 32);
			usleep(HSVC_HND_TRANSPORT_KCP_FAST_RETRY_US);
			retry++;
			if (retry < HSVC_HND_TRANSPORT_KCP_MAX_SEND_RETRY)
				continue;
			ctx->send_eagain_streak++;
			if (ctx->send_eagain_streak >= HSVC_HND_TRANSPORT_KCP_EAGAIN_REOPEN_STREAK) {
				errno = ETIMEDOUT;
				printf("[kcp][transport] send backpressure stuck: sock=%d streak=%u waitsnd=%u xmit=%lu\n",
				       ctx->sock, ctx->send_eagain_streak,
				       (unsigned int)ikcp_waitsnd(ctx->kcp),
				       (unsigned long)ctx->kcp->xmit);
				return -1;
			}
			errno = EAGAIN;
			return -1;
		}
		errno = EINVAL;
		return -1;
	}
}

hsvc_hnd_transport_kcp_ctx_t *hsvc_hnd_transport_kcp_open_ex(hsvc_hnd_transport_sock_t sock,
			     uint32_t conv, const struct sockaddr *peer_addr,
			     socklen_t peer_addr_len,
			     const hsvc_hnd_transport_kcp_tune_t *tune,
			     hsvc_hnd_transport_kcp_channel_t channel_type,
			     uint32_t session_epoch)
{
	hsvc_hnd_transport_kcp_ctx_t *ctx;

	if (sock < 0 ||
	    (peer_addr_len > (socklen_t)sizeof(struct sockaddr_storage)) ||
	    ((peer_addr == NULL) != (peer_addr_len == 0))) {
		return NULL;
	}

	ctx = calloc(1, sizeof(*ctx));
	if (!ctx)
		return NULL;

	ctx->sock = sock;
	ctx->conv = conv;
	ctx->session_epoch = session_epoch;
	ctx->channel_type = channel_type;
	if (peer_addr && peer_addr_len > 0 &&
	    peer_addr_len <= (socklen_t)sizeof(struct sockaddr_storage)) {
		ctx->peer_addr_len = peer_addr_len;
		memcpy(&ctx->peer_addr, peer_addr, peer_addr_len);
		ctx->peer_valid = 1;
	}
	ctx->kcp = ikcp_create(conv, ctx);
	if (!ctx->kcp) {
		free(ctx);
		return NULL;
	}
	ctx->kcp->output = hsvc_hnd_transport_kcp_output;
	/* Use KCP message mode so each HDMI frame keeps its own boundary.
	 * This avoids byte-stream resync failures after sink/source restarts. */
	ctx->kcp->stream = 0;
	hsvc_hnd_transport_kcp_apply_tune(ctx, tune);
	ikcp_update(ctx->kcp, (IUINT32)hsvc_hnd_get_time_ms());
	printf("[kcp][transport] open sock=%d conv=%lu peer_valid=%d ch=%u epoch=%u mtu=%lu mss=%lu soft=%u hard=%u\n",
	       ctx->sock, (unsigned long)ctx->conv, ctx->peer_valid,
	       (unsigned int)ctx->channel_type, (unsigned int)ctx->session_epoch,
	       (unsigned long)ctx->kcp->mtu, (unsigned long)ctx->kcp->mss,
	       ctx->backlog_soft_limit, ctx->backlog_hard_limit);
	return ctx;
}

hsvc_hnd_transport_kcp_ctx_t *hsvc_hnd_transport_kcp_open(hsvc_hnd_transport_sock_t sock,
			  uint32_t conv, const struct sockaddr *peer_addr,
			  socklen_t peer_addr_len)
{
	hsvc_hnd_transport_kcp_tune_t tune = hsvc_hnd_transport_kcp_default_tune();

	return hsvc_hnd_transport_kcp_open_ex(sock, conv, peer_addr, peer_addr_len,
				      &tune,
				      HSVC_HND_TRANSPORT_KCP_CHANNEL_VIDEO,
				      0);
}

void hsvc_hnd_transport_kcp_close(hsvc_hnd_transport_kcp_ctx_t **ctx)
{
	if (ctx && *ctx) {
		if ((*ctx)->kcp) {
			ikcp_release((*ctx)->kcp);
			(*ctx)->kcp = NULL;
		}
		free(*ctx);
		*ctx = NULL;
	}
}

int hsvc_hnd_transport_kcp_send(hsvc_hnd_transport_kcp_ctx_t *ctx, const void *data, size_t size)
{
	if (!ctx || !ctx->kcp || !data || size == 0) {
		errno = EINVAL;
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	}
	if (!ctx->peer_valid) {
		errno = ENOTCONN;
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	}
	if (size > UINT32_MAX) {
		errno = EMSGSIZE;
		printf("[kcp][transport] send reject: sock=%d size=%lu exceeds uint32\n",
		       ctx->sock, (unsigned long)size);
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	}
	if (ctx->kcp->mss > 0) {
		size_t frag_count = (size + (size_t)ctx->kcp->mss - 1U) / (size_t)ctx->kcp->mss;

		if (frag_count >= ctx->kcp->rcv_wnd) {
			errno = EMSGSIZE;
			printf("[kcp][transport] send reject: sock=%d size=%lu frags=%lu wnd=%lu mss=%lu\n",
			       ctx->sock, (unsigned long)size, (unsigned long)frag_count,
			       (unsigned long)ctx->kcp->rcv_wnd,
			       (unsigned long)ctx->kcp->mss);
			return HSVC_HND_TRANSPORT_KCP_ERROR;
		}
	}
	ikcp_update(ctx->kcp, (IUINT32)hsvc_hnd_get_time_ms());
	hsvc_hnd_transport_kcp_pump_input(ctx, 32);
	if (hsvc_hnd_transport_kcp_check_backpressure(ctx, size) != 0) {
		ctx->send_eagain_streak++;
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	}
	if (hsvc_hnd_transport_kcp_send_all(ctx, (const uint8_t *)data, size) != 0) {
		printf("[kcp][transport] send frame failed: sock=%d payload=%lu mss=%lu wnd=%lu xmit=%lu errno=%d\n",
		       ctx->sock, (unsigned long)size,
		       (unsigned long)ctx->kcp->mss,
		       (unsigned long)ctx->kcp->snd_wnd,
		       (unsigned long)ctx->kcp->xmit, errno);
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	}
	ctx->send_eagain_streak = 0;
	ikcp_update(ctx->kcp, (IUINT32)hsvc_hnd_get_time_ms());
	ikcp_flush(ctx->kcp);
	hsvc_hnd_transport_kcp_pump_input(ctx, 32);
	return HSVC_HND_TRANSPORT_KCP_OK;
}

int hsvc_hnd_transport_kcp_recv_ex(hsvc_hnd_transport_kcp_ctx_t *ctx, void *buf, size_t buf_size,
			     unsigned int timeout_ms, size_t *recv_size,
			     hsvc_hnd_transport_kcp_stats_t *stats)
{
	uint64_t start_ms;
	uint8_t packet[2048];

	if (!ctx || !ctx->kcp || !buf || buf_size == 0) {
		errno = EINVAL;
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	}
	if (recv_size)
		*recv_size = 0;

	start_ms = hsvc_hnd_get_time_ms();
	while (1) {
		uint64_t now_ms = hsvc_hnd_get_time_ms();
		uint64_t elapsed_ms = now_ms - start_ms;
		uint64_t remain_ms = (elapsed_ms >= timeout_ms) ? 0 : ((uint64_t)timeout_ms - elapsed_ms);
		int peek_size;

		ikcp_update(ctx->kcp, (IUINT32)now_ms);
		while ((peek_size = ikcp_peeksize(ctx->kcp)) > 0) {
			int n;

			if ((size_t)peek_size > buf_size) {
				printf("[kcp][transport] recv frame too large: size=%d buf=%lu sock=%d\n",
				       peek_size, (unsigned long)buf_size, ctx->sock);
				errno = EMSGSIZE;
				return HSVC_HND_TRANSPORT_KCP_ERROR;
			}

			n = ikcp_recv(ctx->kcp, (char *)buf, peek_size);
			if (n != peek_size) {
				printf("[kcp][transport] recv size mismatch: peek=%d got=%d sock=%d\n",
				       peek_size, n, ctx->sock);
				errno = EPROTO;
				return HSVC_HND_TRANSPORT_KCP_ERROR;
			}

			if (stats) {
				stats->recv_cnt++;
				stats->waitsnd = (unsigned int)ikcp_waitsnd(ctx->kcp);
				stats->last_rtt = (unsigned int)(ctx->kcp->rx_srtt > 0 ? ctx->kcp->rx_srtt : 0);
				if (ctx->kcp->xmit > ctx->last_xmit) {
					stats->retrans_cnt += (ctx->kcp->xmit - ctx->last_xmit);
					ctx->retrans_cnt += (ctx->kcp->xmit - ctx->last_xmit);
				}
			}
			if (recv_size)
				*recv_size = (size_t)n;
			ctx->last_xmit = ctx->kcp->xmit;
			return HSVC_HND_TRANSPORT_KCP_OK;
		}

		if (remain_ms == 0) {
			ctx->timeout_cnt++;
			if (stats)
				stats->timeout_cnt++;
			return HSVC_HND_TRANSPORT_KCP_TIMEOUT;
		}

		{
			IUINT32 check_ts = ikcp_check(ctx->kcp, (IUINT32)now_ms);
			unsigned int wait_ms = (unsigned int)(remain_ms > 1000 ? 1000 : remain_ms);
			fd_set rfds;
			struct timeval tv;
			int sel_ret;

			if (check_ts > (IUINT32)now_ms) {
				IUINT32 kcp_wait = check_ts - (IUINT32)now_ms;
				if (kcp_wait < wait_ms)
					wait_ms = kcp_wait;
			}
			if (wait_ms == 0)
				wait_ms = 1;

			FD_ZERO(&rfds);
			FD_SET(ctx->sock, &rfds);
			tv.tv_sec = wait_ms / 1000;
			tv.tv_usec = (wait_ms % 1000) * 1000;
			sel_ret = select(ctx->sock + 1, &rfds, NULL, NULL, &tv);
			if (sel_ret < 0) {
				if (errno == EINTR)
					continue;
				return HSVC_HND_TRANSPORT_KCP_ERROR;
			}
			if (sel_ret == 0)
				continue;
		}

		while (1) {
			struct sockaddr_storage from_addr;
			socklen_t from_len = sizeof(from_addr);
			ssize_t r;

			r = recvfrom(ctx->sock, packet, sizeof(packet), MSG_DONTWAIT,
				     (struct sockaddr *)&from_addr, &from_len);
			if (r < 0) {
				if (errno == EINTR)
					continue;
				if (errno == EAGAIN || errno == EWOULDBLOCK)
					break;
				return HSVC_HND_TRANSPORT_KCP_ERROR;
			}
			if (r == 0)
				break;

			if (!ctx->peer_valid) {
				ctx->peer_addr = from_addr;
				ctx->peer_addr_len = from_len;
				ctx->peer_valid = 1;
			}
			if (!hsvc_hnd_transport_sockaddr_match(&ctx->peer_addr, ctx->peer_addr_len,
							       &from_addr, from_len)) {
				continue;
			}
			if (ikcp_input(ctx->kcp, (const char *)packet, (long)r) < 0)
			{
				printf("[kcp][transport] input failed: sock=%d bytes=%ld errno=%d\n",
				       ctx->sock, (long)r, errno);
				return HSVC_HND_TRANSPORT_KCP_ERROR;
			}
		}
	}
}

int hsvc_hnd_transport_kcp_get_health(hsvc_hnd_transport_kcp_ctx_t *ctx,
			      hsvc_hnd_transport_kcp_health_t *out)
{
	if (!ctx || !ctx->kcp || !out) {
		errno = EINVAL;
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	}
	memset(out, 0, sizeof(*out));
	out->waitsnd = (unsigned int)ikcp_waitsnd(ctx->kcp);
	out->last_rtt = (unsigned int)(ctx->kcp->rx_srtt > 0 ? ctx->kcp->rx_srtt : 0);
	out->retrans_cnt = ctx->retrans_cnt;
	out->timeout_cnt = ctx->timeout_cnt;
	out->drop_soft_cnt = ctx->backpressure_drop_soft_cnt;
	out->drop_hard_cnt = ctx->backpressure_drop_hard_cnt;
	out->send_eagain_streak = ctx->send_eagain_streak;
	return HSVC_HND_TRANSPORT_KCP_OK;
}

int hsvc_hnd_transport_kcp_reset(hsvc_hnd_transport_kcp_ctx_t **ctx,
			 hsvc_hnd_transport_sock_t sock,
			 uint32_t conv, const struct sockaddr *peer_addr,
			 socklen_t peer_addr_len,
			 const hsvc_hnd_transport_kcp_tune_t *tune,
			 hsvc_hnd_transport_kcp_channel_t channel_type,
			 uint32_t session_epoch)
{
	hsvc_hnd_transport_kcp_ctx_t *new_ctx;

	if (!ctx) {
		errno = EINVAL;
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	}
	hsvc_hnd_transport_kcp_close(ctx);
	new_ctx = hsvc_hnd_transport_kcp_open_ex(sock, conv, peer_addr, peer_addr_len,
						 tune, channel_type, session_epoch);
	if (!new_ctx)
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	*ctx = new_ctx;
	return HSVC_HND_TRANSPORT_KCP_OK;
}
