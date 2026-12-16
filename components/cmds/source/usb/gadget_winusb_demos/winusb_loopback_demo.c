#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/time.h>
#include <sys/poll.h>
#include <malloc.h>
#include <errno.h>

#include "winusb_loopback_demo.h"

#define WINUSB_LOOPBACK_BUF_LEN (2 * 1024 * 1024)
#define WINUSB_LOOPBACK_SLOT_MAX 3
#define WINUSB_LOOPBACK_DRAIN_POLL_MS 20
#define WINUSB_LOOPBACK_PORT_INVALID (-1)

enum winusb_loopback_node_type {
	WINUSB_LOOPBACK_NODE_LEGACY = 0,
	WINUSB_LOOPBACK_NODE_PORT,
};

struct winusb_loopback_ctx {
	enum winusb_loopback_node_type node_type;
	int port_num;
	int slot_id;
	int stop_requested;
	int running;
	int open_fail_log_once;
	int poll_timeout_log_once;
	pthread_t thread;
	size_t read_chunk_len;
	char devpath[32];
};

static struct winusb_loopback_ctx g_loopback_ctxs[WINUSB_LOOPBACK_SLOT_MAX] = {
	{
		.node_type = WINUSB_LOOPBACK_NODE_LEGACY,
		.port_num = WINUSB_LOOPBACK_PORT_INVALID,
		.slot_id = 0,
	},
	{
		.node_type = WINUSB_LOOPBACK_NODE_PORT,
		.port_num = 0,
		.slot_id = 1,
	},
	{
		.node_type = WINUSB_LOOPBACK_NODE_PORT,
		.port_num = 1,
		.slot_id = 2,
	},
};

static struct winusb_loopback_ctx *winusb_loopback_get_legacy_ctx(void)
{
	return &g_loopback_ctxs[0];
}

static struct winusb_loopback_ctx *winusb_loopback_get_port_ctx(int port_num)
{
	int i;

	for (i = 0; i < WINUSB_LOOPBACK_SLOT_MAX; i++) {
		if (g_loopback_ctxs[i].node_type != WINUSB_LOOPBACK_NODE_PORT)
			continue;
		if (g_loopback_ctxs[i].port_num == port_num)
			return &g_loopback_ctxs[i];
	}

	return NULL;
}

static void winusb_loopback_fill_devpath(struct winusb_loopback_ctx *ctx)
{
	if (ctx->node_type == WINUSB_LOOPBACK_NODE_LEGACY)
		snprintf(ctx->devpath, sizeof(ctx->devpath), "/dev/winusb");
	else
		snprintf(ctx->devpath, sizeof(ctx->devpath),
			"/dev/winusb%d", ctx->port_num);
}

static int winusb_loopback_sleep_or_stop(struct winusb_loopback_ctx *ctx,
	int sleep_ms)
{
	int waited_ms = 0;

	while (!ctx->stop_requested && waited_ms < sleep_ms) {
		usleep(20 * 1000);
		waited_ms += 20;
	}

	return ctx->stop_requested;
}

static void *winusb_loopback_worker(void *arg)
{
	struct winusb_loopback_ctx *ctx = arg;
	uint8_t *buf;
	int fd = -1;
	struct pollfd pfd;
	int poll_ret;
	size_t read_chunk_len;

	buf = memalign(32, WINUSB_LOOPBACK_BUF_LEN);
	if (!buf) {
		printf("Cannot malloc enough memory (%d bytes)\n",
			WINUSB_LOOPBACK_BUF_LEN);
		ctx->running = 0;
		return NULL;
	}

	ctx->running = 1;
	ctx->open_fail_log_once = 0;
	ctx->poll_timeout_log_once = 0;
	winusb_loopback_fill_devpath(ctx);
	read_chunk_len = ctx->read_chunk_len ? ctx->read_chunk_len :
		WINUSB_LOOPBACK_BUF_LEN;
	if (read_chunk_len > WINUSB_LOOPBACK_BUF_LEN)
		read_chunk_len = WINUSB_LOOPBACK_BUF_LEN;
	printf("[winusb-demo] worker start: slot=%d port=%d path=%s read_chunk=%u\n",
		ctx->slot_id, ctx->port_num, ctx->devpath,
		(unsigned int)read_chunk_len);

	while (!ctx->stop_requested) {
		if (fd < 0) {
			if (ctx->stop_requested)
				break;
			printf("[winusb-demo] opening %s ...\n", ctx->devpath);
			fd = open(ctx->devpath, O_RDWR);
			if (fd < 0) {
				if (!ctx->open_fail_log_once) {
					printf("[winusb-demo] open %s failed, errno=%d\n",
						ctx->devpath, errno);
					ctx->open_fail_log_once = 1;
				}
				if (winusb_loopback_sleep_or_stop(ctx, 200))
					break;
				continue;
			}
			ctx->open_fail_log_once = 0;
			printf("[winusb-demo] open %s success, fd=%d\n",
				ctx->devpath, fd);
		}

		pfd.fd = fd;
		pfd.events = POLLIN | POLLRDNORM;
		pfd.revents = 0;

		poll_ret = poll(&pfd, 1, 500);
		if (poll_ret < 0) {
			printf("[winusb-demo] poll %s failed, errno=%d\n",
				ctx->devpath, errno);
			close(fd);
			fd = -1;
			if (winusb_loopback_sleep_or_stop(ctx, 100))
				break;
			continue;
		}
		if (poll_ret == 0) {
			if (!ctx->poll_timeout_log_once) {
				printf("[winusb-demo] poll timeout on %s, waiting for host data\n",
					ctx->devpath);
				ctx->poll_timeout_log_once = 1;
			}
			continue;
		}

		ctx->poll_timeout_log_once = 0;
		printf("[winusb-demo] poll wakeup on %s, revents=0x%x\n",
			ctx->devpath, pfd.revents);

		if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
			printf("[winusb-demo] device event error on %s, revents=0x%x\n",
				ctx->devpath, pfd.revents);
			close(fd);
			fd = -1;
			if (winusb_loopback_sleep_or_stop(ctx, 100))
				break;
			continue;
		}

		if (pfd.revents & (POLLIN | POLLRDNORM)) {
			int rd;
			int total_rd;
			int wr_total = 0;
			int read_rounds = 1;
			struct timeval tv_r_start, tv_r_end;
			struct timeval tv_w_start, tv_w_end;
			size_t first_read_len;

			gettimeofday(&tv_r_start, NULL);
			first_read_len = read_chunk_len;
			if (first_read_len > WINUSB_LOOPBACK_BUF_LEN)
				first_read_len = WINUSB_LOOPBACK_BUF_LEN;
			rd = read(fd, buf, first_read_len);

			if (rd < 0) {
				printf("[winusb-demo] read %s failed, errno=%d\n",
					ctx->devpath, errno);
				close(fd);
				fd = -1;
				if (winusb_loopback_sleep_or_stop(ctx, 100))
					break;
				continue;
			}

			if (rd == 0) {
				printf("[winusb-demo] read %s got 0 byte\n", ctx->devpath);
				continue;
			}

			total_rd = rd;

			/*
			 * Aggregate follow-up chunks that arrive shortly after the
			 * first read, so the demo can echo a larger host transfer
			 * back in one write instead of fragment-by-fragment.
			 */
			while (!ctx->stop_requested && total_rd < WINUSB_LOOPBACK_BUF_LEN) {
				int remain;
				int next_rd;

				pfd.fd = fd;
				pfd.events = POLLIN | POLLRDNORM;
				pfd.revents = 0;

				poll_ret = poll(&pfd, 1, WINUSB_LOOPBACK_DRAIN_POLL_MS);
				if (poll_ret <= 0)
					break;
				if (!(pfd.revents & (POLLIN | POLLRDNORM)))
					break;

				remain = WINUSB_LOOPBACK_BUF_LEN - total_rd;
				if (remain > read_chunk_len)
					remain = read_chunk_len;
				next_rd = read(fd, buf + total_rd, remain);
				if (next_rd < 0) {
					printf("[winusb-demo] drain read %s failed, errno=%d\n",
						ctx->devpath, errno);
					close(fd);
					fd = -1;
					break;
				}
				if (next_rd == 0)
					break;

				total_rd += next_rd;
				read_rounds++;
			}
			gettimeofday(&tv_r_end, NULL);

			if (fd < 0) {
				if (ctx->stop_requested)
					break;
				if (winusb_loopback_sleep_or_stop(ctx, 100))
					break;
				continue;
			}

			printf("[winusb-demo] aggregated %d bytes from %d read round(s) on %s\n",
				total_rd, read_rounds, ctx->devpath);

			gettimeofday(&tv_w_start, NULL);
			while (wr_total < total_rd) {
				int wr = write(fd, buf + wr_total, total_rd - wr_total);

				if (wr < 0) {
					printf("[winusb-demo] write %s failed after %d/%d bytes, errno=%d\n",
						ctx->devpath, wr_total, total_rd, errno);
					close(fd);
					fd = -1;
					break;
				}
				wr_total += wr;
			}
			gettimeofday(&tv_w_end, NULL);

			{
				long long read_us =
					(tv_r_end.tv_sec - tv_r_start.tv_sec) * 1000000LL +
					(tv_r_end.tv_usec - tv_r_start.tv_usec);
				long long write_us =
					(tv_w_end.tv_sec - tv_w_start.tv_sec) * 1000000LL +
					(tv_w_end.tv_usec - tv_w_start.tv_usec);
				double read_mbs = read_us ?
					((double)total_rd * 1000000.0) / (double)read_us / 1048576.0 :
					0.0;
				double write_mbs = write_us ?
					((double)wr_total * 1000000.0) / (double)write_us / 1048576.0 :
					0.0;

				printf("[%s] read=%d bytes, %.2f MB/s; write=%d bytes, %.2f MB/s\n",
					ctx->devpath, total_rd, read_mbs, wr_total, write_mbs);
			}
		}
	}

	if (fd >= 0)
		close(fd);
	free(buf);

	ctx->running = 0;
	ctx->stop_requested = 0;
	printf("[winusb-demo] worker stop: slot=%d port=%d path=%s\n",
		ctx->slot_id, ctx->port_num, ctx->devpath);
	return NULL;
}

static int winusb_loopback_demo_start_ctx(struct winusb_loopback_ctx *ctx)
{
	if (!ctx)
		return -1;

	if (ctx->running) {
		winusb_loopback_fill_devpath(ctx);
		printf("[winusb-demo] already running on %s\n", ctx->devpath);
		return 0;
	}

	ctx->stop_requested = 0;
	ctx->running = 1;
	winusb_loopback_fill_devpath(ctx);
	printf("[winusb-demo] create worker: slot=%d port=%d path=%s\n",
		ctx->slot_id, ctx->port_num, ctx->devpath);
	if (pthread_create(&ctx->thread, NULL,
			winusb_loopback_worker, ctx) != 0) {
		printf("[winusb-demo] cannot create loopback pthread for path %s\n",
			ctx->devpath);
		ctx->running = 0;
		return -1;
	}

	return 0;
}

static int winusb_loopback_demo_stop_ctx(struct winusb_loopback_ctx *ctx)
{
	if (!ctx)
		return -1;

	if (!ctx->running)
		return 0;

	winusb_loopback_fill_devpath(ctx);
	printf("[winusb-demo] stop worker request: slot=%d port=%d path=%s\n",
		ctx->slot_id, ctx->port_num, ctx->devpath);
	ctx->stop_requested = 1;
	pthread_join(ctx->thread, NULL);
	ctx->running = 0;
	ctx->stop_requested = 0;
	return 0;
}

int winusb_loopback_demo_start_legacy(void)
{
	return winusb_loopback_demo_start_ctx(winusb_loopback_get_legacy_ctx());
}

int winusb_loopback_demo_stop_legacy(void)
{
	return winusb_loopback_demo_stop_ctx(winusb_loopback_get_legacy_ctx());
}

int winusb_loopback_demo_start_port(int port_num)
{
	return winusb_loopback_demo_start_port_ex(port_num,
		WINUSB_LOOPBACK_BUF_LEN);
}

int winusb_loopback_demo_start_port_ex(int port_num, size_t read_chunk_len)
{
	struct winusb_loopback_ctx *ctx;

	ctx = winusb_loopback_get_port_ctx(port_num);
	if (!ctx)
		return -1;

	if (!read_chunk_len || read_chunk_len > WINUSB_LOOPBACK_BUF_LEN)
		read_chunk_len = WINUSB_LOOPBACK_BUF_LEN;
	ctx->read_chunk_len = read_chunk_len;
	return winusb_loopback_demo_start_ctx(ctx);
}

int winusb_loopback_demo_stop_port(int port_num)
{
	return winusb_loopback_demo_stop_ctx(
		winusb_loopback_get_port_ctx(port_num));
}

void winusb_loopback_demo_stop_all(void)
{
	int i;

	for (i = 0; i < WINUSB_LOOPBACK_SLOT_MAX; i++)
		winusb_loopback_demo_stop_ctx(&g_loopback_ctxs[i]);
}
