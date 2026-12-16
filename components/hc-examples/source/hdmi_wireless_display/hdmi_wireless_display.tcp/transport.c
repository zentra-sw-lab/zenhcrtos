/**
 * transport.c - Socket abstraction for HDMI wireless (TCP/UDP)
 */
#include "transport.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/select.h>
#include <sys/uio.h>
#include <netinet/tcp.h>

#define LISTEN_QUEUE_LEN  20
#define KEEPALIVE_IDLE_SEC  60
#define KEEPALIVE_INTVL_SEC 2
#define KEEPALIVE_CNT       3

transport_sock_t transport_socket_create(uint16_t port, int is_udp)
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
		return TRANSPORT_INVALID_SOCK;
	}

	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

	opt = 4 * 1024 * 1024;
	setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &opt, sizeof(opt));

	if (port != 0) {
		setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &opt, sizeof(opt));
		if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
			perror("transport: bind");
			close(fd);
			return TRANSPORT_INVALID_SOCK;
		}
	}

	return fd;
}

transport_sock_t transport_listen_create(uint16_t port)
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
		return TRANSPORT_INVALID_SOCK;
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
		return TRANSPORT_INVALID_SOCK;
	}

	if (listen(fd, LISTEN_QUEUE_LEN) != 0) {
		perror("transport: listen");
		close(fd);
		return TRANSPORT_INVALID_SOCK;
	}

	return fd;
}

/* Set TCP_NODELAY on an accepted/connected TCP socket to disable Nagle
 * algorithm and reduce latency for real-time streaming. */
void transport_tcp_set_nodelay(transport_sock_t sock)
{
	int flag = 1;
	setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
}

void transport_socket_close(transport_sock_t *sock)
{
	if (sock && *sock >= 0) {
		close(*sock);
		*sock = TRANSPORT_INVALID_SOCK;
	}
}

int transport_tcp_send(transport_sock_t sock, const void *data, size_t size)
{
	const uint8_t *p = data;
	size_t remain = size;
	ssize_t n;

	while (remain > 0) {
		n = send(sock, p, remain, 0);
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

int transport_tcp_send2(transport_sock_t sock,
			const void *hdr, size_t hdr_size,
			const void *payload, size_t payload_size)
{
	struct iovec iov[2];
	size_t total = hdr_size + payload_size;
	ssize_t n;

	iov[0].iov_base = (void *)hdr;
	iov[0].iov_len  = hdr_size;
	iov[1].iov_base = (void *)payload;
	iov[1].iov_len  = payload_size;

	while (total > 0) {
		n = writev(sock, iov, 2);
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

int transport_tcp_recv(transport_sock_t sock, void *buf, size_t size)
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

transport_sock_t transport_tcp_accept(transport_sock_t listen_sock)
{
	return accept(listen_sock, NULL, NULL);
}

#include <crc32.h>

#define UDP_RECV_TIMEOUT_MS  500

int transport_udp_send(transport_sock_t sock, const void *data, size_t size,
		       const struct sockaddr *addr, socklen_t addr_len)
{
	/* Atomic counter shared by all sockets; audio and video use separate
	 * sockets so their receivers never mix sequences. The atomic op avoids
	 * a data race when audio and video sender threads call concurrently. */
	static volatile uint32_t s_frame_seq_atomic = 0;
	const uint8_t *payload = data;
	uint8_t packet[UDP_SEG_LENGTH];
	udp_header *hdr = (udp_header *)packet;
	size_t remain = size;
	size_t payload_len;
	size_t seg_nums;
	uint16_t frame_seq;
	ssize_t n;

	if (sock < 0 || data == NULL || size == 0 || addr == NULL)
		return -1;

	/* Embed a per-frame sequence number in the upper 16 bits of seg_id so
	 * the receiver can detect incomplete frames from a previous burst and
	 * discard them instead of silently mis-assembling them. */
	frame_seq = (uint16_t)(__sync_fetch_and_add(&s_frame_seq_atomic, 1) & 0xFFFF);

	seg_nums = (size + UDP_MAX_PAYLOAD_LEN - 1) / UDP_MAX_PAYLOAD_LEN;
	for (uint32_t seg = 0; seg < seg_nums; seg++) {
		payload_len = remain > UDP_MAX_PAYLOAD_LEN ? UDP_MAX_PAYLOAD_LEN : remain;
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

int transport_udp_recv_ex(transport_sock_t sock, void *buf, size_t buf_size,
			  unsigned int timeout_ms, transport_udp_stats_t *stats)
{
	uint8_t packet[1500];
	udp_header *hdr = (udp_header *)packet;
	uint8_t *payload = packet + sizeof(udp_header);
	ssize_t n;
	size_t packet_size;
	size_t payload_len;
	size_t frame_offset;
	/* Track per-frame reassembly state */
	uint32_t cur_frame_seq = (uint32_t)-1; /* invalid sentinel */
	uint32_t seg_recv_cnt = 0;
	fd_set rfds;
	struct timeval tv;

	while (1) {
		FD_ZERO(&rfds);
		FD_SET(sock, &rfds);
		tv.tv_sec = timeout_ms / 1000;
		tv.tv_usec = (timeout_ms % 1000) * 1000;

		if (select(sock + 1, &rfds, NULL, NULL, &tv) <= 0) {
			if (stats) {
				stats->timeout_cnt++;
				if (stats->timeout_cnt <= 3 || (stats->timeout_cnt % 50) == 0) {
					printf("[sink] udp_recv timeout #%u (sock=%d)\n",
					       stats->timeout_cnt, sock);
					fflush(stdout);
				}
			}
			return TRANSPORT_UDP_TIMEOUT;
		}

		n = recvfrom(sock, packet, sizeof(packet), 0, NULL, NULL);
		if (n < 0)
			continue;
		packet_size = (size_t)n;

		if (hdr->magic != 0xdeadbeef)
			continue;

		if (packet_size < sizeof(udp_header) || hdr->seg_len != packet_size)
			continue;

		if (crc32(0, (uint8_t *)hdr, sizeof(udp_header) - sizeof(uint32_t)) != hdr->crc_val)
			continue;

		/* Upper 16 bits = frame sequence; lower 16 bits = segment index */
		uint16_t pkt_frame_seq = (uint16_t)(hdr->seg_id >> 16);
		uint16_t pkt_seg_idx   = (uint16_t)(hdr->seg_id & 0xFFFF);

		/* seg_nums is validated; buffer bounds checked below. */
		if (pkt_seg_idx >= hdr->seg_nums)
			continue;

		/* If this packet belongs to a new frame, reset reassembly state.
		 * Any previously partially-received frame is silently dropped. */
		if (pkt_frame_seq != (uint16_t)cur_frame_seq) {
			cur_frame_seq = pkt_frame_seq;
			seg_recv_cnt  = 0;
		}

		payload_len  = packet_size - sizeof(udp_header);
		frame_offset = (size_t)pkt_seg_idx * UDP_MAX_PAYLOAD_LEN;
		if (frame_offset + payload_len > buf_size)
			return TRANSPORT_UDP_ERROR;

		memcpy((uint8_t *)buf + frame_offset, payload, payload_len);
		seg_recv_cnt++;

		if (seg_recv_cnt == hdr->seg_nums && (uint32_t)(pkt_seg_idx + 1) == hdr->seg_nums) {
			if (stats) {
				stats->recv_cnt++;
				if (stats->recv_cnt <= 3 || (stats->recv_cnt % 100) == 0) {
					printf("[sink] udp_recv ok #%u (seg_nums=%lu)\n",
					       stats->recv_cnt, (unsigned long)hdr->seg_nums);
					fflush(stdout);
				}
			}
			return TRANSPORT_UDP_OK;
		}
	}
}

/* Returns 0 on success (TRANSPORT_UDP_OK), non-zero on timeout or error. */
int transport_udp_recv(transport_sock_t sock, void *buf, size_t buf_size, unsigned int timeout_ms)
{
	return transport_udp_recv_ex(sock, buf, buf_size, timeout_ms, NULL);
}
