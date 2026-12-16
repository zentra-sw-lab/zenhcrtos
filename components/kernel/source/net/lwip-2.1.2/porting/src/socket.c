/*
 * Copyright (c) 2013-2019 Huawei Technologies Co., Ltd. All rights reserved.
 * Copyright (c) 2020-2021 Huawei Device Co., Ltd. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this list of
 *    conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice, this list
 *    of conditions and the following disclaimer in the documentation and/or other materials
 *    provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its contributors may be used
 *    to endorse or promote products derived from this software without specific prior written
 *    permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
 * OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 * OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
 * ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include <nuttx/config.h>

#include <nuttx/kmalloc.h>
#include <nuttx/fs/fs.h>

#include <assert.h>
#include <fcntl.h>
#include <nuttx/errno.h>
#include <debug.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <packet/af_packet.h>
#include <linux/netlink.h>
#include <string.h>
#include <stdint.h>

#ifdef CONFIG_NET_LWIP_SACK
#include <lwip/sockets.h>
#include <linux/mutex.h>

#include "inode.h"

#if !LWIP_COMPAT_SOCKETS

struct socket_t {
	int family;
	union {
		int sockf_lwipfd;
		struct af_packet *sockf_pafpacket;
#ifdef CONFIG_PREBUILTS_NETLINK
		struct netlink_sock *sockf_netlink;
#endif
	} sock_family;
	char *unix_path;  /* For AF_LOCAL/AF_UNIX: dynamically allocated path for port mapping cleanup (NULL if not AF_LOCAL) */
};

#define sock_lwipfd		sock_family.sockf_lwipfd
#define sock_pafpacket		sock_family.sockf_pafpacket
#define sock_netlink		sock_family.sockf_netlink

#define CHECK_NULL_PTR(ptr)                                                    \
	do {                                                                   \
		if (ptr == NULL) {                                             \
			set_errno(EFAULT);                                     \
			return -1;                                             \
		}                                                              \
	} while (0)

/* Unix socket path to TCP port mapping for AF_LOCAL support */
#define UNIX_SOCKET_PORT_BASE 32768
#define UNIX_SOCKET_PORT_MAX  65535

struct unix_socket_mapping {
	char path[108];              /* Unix socket path */
	uint16_t port;               /* TCP port */
	int ref_count;               /* Reference count */
	struct unix_socket_mapping *next;
};

static struct unix_socket_mapping *unix_socket_map = NULL;
static uint16_t unix_socket_port_next = UNIX_SOCKET_PORT_BASE;
static DEFINE_MUTEX(unix_socket_map_mutex);

/* Find port for a given Unix socket path */
static uint16_t unix_socket_find_port(const char *path)
{
	struct unix_socket_mapping *entry;
	uint16_t port = 0;

	if (!path) {
		return 0;
	}

	mutex_lock(&unix_socket_map_mutex);
	for (entry = unix_socket_map; entry != NULL; entry = entry->next) {
		if (strcmp(entry->path, path) == 0) {
			port = entry->port;
			mutex_unlock(&unix_socket_map_mutex);
			return port;
		}
	}
	mutex_unlock(&unix_socket_map_mutex);
	return 0;
}

/* Allocate a new port and register path mapping */
static uint16_t unix_socket_allocate_port(const char *path)
{
	struct unix_socket_mapping *entry;
	uint16_t port;
	int retries = 0;

	if (!path || path[0] == '\0') {
		return 0;
	}

	mutex_lock(&unix_socket_map_mutex);

	/* Check if path already exists */
	for (entry = unix_socket_map; entry != NULL; entry = entry->next) {
		if (strcmp(entry->path, path) == 0) {
			entry->ref_count++;
			port = entry->port;
			mutex_unlock(&unix_socket_map_mutex);
			return port;
		}
	}

	/* Allocate new port (try to find available port) */
	port = unix_socket_port_next;
	do {
		/* Check if port is already in use */
		int port_in_use = 0;
		for (entry = unix_socket_map; entry != NULL; entry = entry->next) {
			if (entry->port == port) {
				port_in_use = 1;
				break;
			}
		}

		if (!port_in_use) {
			break;
		}

		port++;
		if (port >= UNIX_SOCKET_PORT_MAX) {
			port = UNIX_SOCKET_PORT_BASE;
		}
		retries++;
	} while (retries < (UNIX_SOCKET_PORT_MAX - UNIX_SOCKET_PORT_BASE + 1));

	if (retries >= (UNIX_SOCKET_PORT_MAX - UNIX_SOCKET_PORT_BASE + 1)) {
		/* No available port */
		mutex_unlock(&unix_socket_map_mutex);
		return 0;
	}

	/* Create new mapping entry */
	entry = zalloc(sizeof(*entry));
	if (!entry) {
		mutex_unlock(&unix_socket_map_mutex);
		return 0;
	}

	strncpy(entry->path, path, sizeof(entry->path) - 1);
	entry->path[sizeof(entry->path) - 1] = '\0';
	entry->port = port;
	entry->ref_count = 1;
	entry->next = unix_socket_map;
	unix_socket_map = entry;

	unix_socket_port_next = port + 1;
	if (unix_socket_port_next >= UNIX_SOCKET_PORT_MAX) {
		unix_socket_port_next = UNIX_SOCKET_PORT_BASE;
	}

	mutex_unlock(&unix_socket_map_mutex);
	return port;
}

/* Release port mapping (decrease reference count) */
static void unix_socket_release_port(const char *path)
{
	struct unix_socket_mapping *entry, *prev = NULL;

	if (!path || path[0] == '\0') {
		return;
	}

	mutex_lock(&unix_socket_map_mutex);
	for (entry = unix_socket_map; entry != NULL; prev = entry, entry = entry->next) {
		if (strcmp(entry->path, path) == 0) {
			entry->ref_count--;
			if (entry->ref_count <= 0) {
				if (prev) {
					prev->next = entry->next;
				} else {
					unix_socket_map = entry->next;
				}
				kmm_free(entry);
			}
			break;
		}
	}
	mutex_unlock(&unix_socket_map_mutex);
}

/* Extract path from sockaddr_un (support abstract namespace) */
static const char *unix_socket_extract_path(const struct sockaddr_un *un_addr, socklen_t namelen)
{
	if (!un_addr || namelen < offsetof(struct sockaddr_un, sun_path)) {
		return NULL;
	}

	/* Abstract namespace: sun_path[0] == '\0', path starts at sun_path[1] */
	if (un_addr->sun_path[0] == '\0') {
		return &un_addr->sun_path[1];
	}

	/* Filesystem path */
	return un_addr->sun_path;
}

static int sock_file_open(FAR struct file *filep);
static int sock_file_close(FAR struct file *filep);
static ssize_t sock_file_read(FAR struct file *filep, FAR char *buffer,
			      size_t buflen);
static ssize_t sock_file_write(FAR struct file *filep, FAR const char *buffer,
			       size_t buflen);
static int sock_file_ioctl(FAR struct file *filep, int cmd, unsigned long arg);

static int sock_file_poll(FAR struct file *filep, poll_table *wait);

static struct socket_t *file_socket(FAR struct file *filep);

static struct socket_t *sockfd_socket(int sockfd);

static const struct file_operations g_sock_fileops = {
	sock_file_open, /* open */
	sock_file_close, /* close */
	sock_file_read, /* read */
	sock_file_write, /* write */
	NULL, /* seek */
	sock_file_ioctl, /* ioctl */
	sock_file_poll /* poll */
#ifndef CONFIG_DISABLE_PSEUDOFS_OPERATIONS
	,
	NULL /* unlink */
#endif
};

static struct inode g_sock_inode = {
	.i_peer = NULL, /* i_peer */
	.i_child = NULL, /* i_child */
	.i_crefs = 1, /* i_crefs */
	.i_flags = FSNODEFLAG_TYPE_SOCKET, /* i_flags */
	.u = {
	        &g_sock_fileops /* u */
	}
};

static int sock_file_open(FAR struct file *filep)
{
	return 0;
}

static int sock_file_close(FAR struct file *filep)
{
	struct socket_t *psock = file_socket(filep);
	int ret = 0;

	CHECK_NULL_PTR(psock);

	filep->f_priv = NULL;

	/* 注意：VFS层已经统一处理了read/write与close的同步，通过f_closing标志。
	 * 这里不需要设置closed标志，直接释放资源即可。
	 */

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_close(psock->sock_pafpacket, NULL);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_release(psock->sock_netlink);
		break;
#endif
	case AF_LOCAL:
		/* Release port mapping if path was set */
		if (psock->unix_path != NULL && psock->unix_path[0] != '\0') {
			unix_socket_release_port(psock->unix_path);
		}
		/* Free dynamically allocated path */
		if (psock->unix_path != NULL) {
			kmm_free(psock->unix_path);
			psock->unix_path = NULL;
		}
		ret = lwip_socks_close(psock->sock_lwipfd, NULL);
		break;
	default:
		ret = lwip_socks_close(psock->sock_lwipfd, NULL);
		break;
	}

	/* Note: VFS layer already handles poll/close synchronization via filep->f_poll_wait */
	/* No need to wake up psock->poll_wq here */

	free(psock);

	return ret;
}

static ssize_t sock_file_read(FAR struct file *filep, FAR char *buffer,
			      size_t buflen)
{
	struct socket_t *psock = file_socket(filep);
	int ret = 0;

	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_recv(psock->sock_pafpacket, buffer, buflen, 0);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_recvmsg(psock->sock_netlink, (struct msghdr *)buffer, buflen, 0);
		break;
#endif
	default:
		ret = lwip_recv(psock->sock_lwipfd, buffer, buflen, 0);
		break;
	}

	return ret;
}

static ssize_t sock_file_write(FAR struct file *filep, FAR const char *buffer,
			       size_t buflen)
{

	struct socket_t *psock = file_socket(filep);
	int ret = 0;

	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_send(psock->sock_pafpacket, buffer, buflen, 0);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_sendmsg(psock->sock_netlink, (struct msghdr *)buffer, buflen);
		break;
#endif
	default:
		ret = lwip_send(psock->sock_lwipfd, buffer, buflen, 0);
		break;
	}

	return ret;
}

static int sock_file_ioctl(FAR struct file *filep, int cmd, unsigned long arg)
{
	struct socket_t *psock = file_socket(filep);
	int ret = 0;

	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_ioctl(psock->sock_pafpacket, cmd, (void *)arg);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_ioctl(psock->sock_netlink, (long)cmd, (void *)arg);
		break;
#endif
	default:
		ret = lwip_socks_ioctl(psock->sock_lwipfd, (long)cmd, (void *)arg);
		break;
	}

	return ret;
}

static int sock_file_poll(FAR struct file *filep, poll_table *wait)
{
	struct socket_t *psock = file_socket(filep);
	int ret = 0;

	CHECK_NULL_PTR(psock);

	/* 注意：VFS层已经统一处理了poll与close的同步，在调用驱动层poll方法之前
	 * 会检查f_inode == NULL和f_closing标志。如果文件正在关闭，不会调用驱动层poll方法。
	 * 因此这里不需要检查closed标志。
	 */

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_poll(psock->sock_pafpacket, filep, wait);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_poll(filep, psock->sock_netlink, wait);
		break;
#endif
	default:
		ret = lwip_socks_poll(psock->sock_lwipfd, filep, wait);
		break;
	}

	return ret;
}

static int sockfd_allocate(FAR void *psock, int oflags)
{
	int sockfd;

	sockfd = files_allocate(&g_sock_inode, oflags, 0, psock, 0);
	if (sockfd >= 0) {
		inode_addref(&g_sock_inode);
	}

	return sockfd;
}

static struct socket_t *file_socket(FAR struct file *filep)
{
	if (filep != NULL && filep->f_inode != NULL &&
	    INODE_IS_SOCKET(filep->f_inode)) {
		return (struct socket_t *)filep->f_priv;
	}

	return NULL;
}

static struct socket_t *sockfd_socket(int sockfd)
{
	FAR struct file *filep;

	if (fs_getfilep(sockfd, &filep) < 0) {
		return NULL;
	}

	return (struct socket_t *)file_socket(filep);
}

int socket(int domain, int type, int protocol)
{
	int oflags = O_RDWR;
	struct socket_t *psock;
	int lwipfd = -1;
	int ret;

	if (type & SOCK_CLOEXEC) {
		//oflags |= O_CLOEXEC;
	}

	if (type & SOCK_NONBLOCK) {
		oflags |= O_NONBLOCK;
	}

	psock = zalloc(sizeof(*psock));
	if (!psock) {
		set_errno(ENOMEM);
		return -ENOMEM;
	}

	psock->family = domain;
	psock->unix_path = NULL;  /* Initialize unix_path (only allocated for AF_LOCAL) */

	switch (domain) {
	case AF_PACKET:
		psock->sock_pafpacket = packet_socket(domain, type & SOCK_TYPE_MASK, protocol);
		if (psock->sock_pafpacket == NULL) {
			printf("ERROR: packet_socket() failed\n");
			goto __error_handle;
		}
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		psock->sock_netlink = netlink_create(domain, type & SOCK_TYPE_MASK, protocol, 0);
		if (psock->sock_netlink == NULL) {
			printf("%s:%d:ERROR: netlink_create() failed\n", __func__, __LINE__);
			goto __error_handle;
		}
		break;
#endif
	case AF_LOCAL:
		/* Use AF_INET loopback to simulate AF_LOCAL */
		ret = lwip_socket(AF_INET, type & SOCK_TYPE_MASK, 0);
		if (ret < 0) {
			printf("ERROR: psock_socket() failed: %d\n", ret);
			goto __error_handle;
		}
		lwipfd = ret;
		psock->sock_lwipfd = ret;
		break;
	default:
		ret = lwip_socket(domain, type & SOCK_TYPE_MASK, protocol);
		if (ret < 0) {
			printf("ERROR: psock_socket() failed: %d\n", ret);
			goto __error_handle;
		}
		lwipfd = ret;
		psock->sock_lwipfd = ret;
		break;
	}


	ret = sockfd_allocate(psock, oflags);
	if (ret < 0) {
		printf("ERROR: Failed to allocate a socket descriptor\n");
		goto __error_handle;
	}

	return ret;

__error_handle:
	if (lwipfd > 0)
		lwip_close(lwipfd);

	if (psock->sock_pafpacket != NULL)
		packet_close(psock->sock_pafpacket, NULL);
#ifdef CONFIG_PREBUILTS_NETLINK
	if (psock->sock_netlink != NULL)
		netlink_release(psock->sock_netlink);
#endif

	kmm_free(psock);
	return ERROR;
}

int accept(int s, struct sockaddr *addr, socklen_t *addrlen)
{
	int oflags = O_RDWR;
	struct socket_t *psock = sockfd_socket(s);
	struct socket_t *psock_new = NULL;
	int lwipfd = -1;
	int ret;

	CHECK_NULL_PTR(psock);

	psock_new = zalloc(sizeof(*psock_new));
	if (!psock_new) {
		set_errno(ENOMEM);
		return -ENOMEM;
	}

	psock_new->family = psock->family;
	psock_new->unix_path = NULL;  /* Initialize unix_path (only allocated for AF_LOCAL) */

	switch (psock->family) {
	case AF_PACKET:
		psock_new->sock_pafpacket = packet_accept(psock->sock_pafpacket, addr, addrlen);
		if (psock_new->sock_pafpacket == NULL) {
			printf("ERROR: packet_accept() failed\n");
			goto __error_handle;
		}
		break;
	case AF_NETLINK:
		printf("netlink_accept\n");
		break;
	case AF_LOCAL:
		/* Accept on AF_INET socket (used to simulate AF_LOCAL) */
		ret = lwip_accept(psock->sock_lwipfd, addr, addrlen);
		if (ret < 0) {
			printf("ERROR: psock_accept() failed: %d\n", ret);
			goto __error_handle;
		}
		lwipfd = ret;
		psock_new->sock_lwipfd = ret;
		/* Inherit path from listening socket (if present) */
		if (psock->unix_path != NULL && psock->unix_path[0] != '\0') {
			size_t path_len = strlen(psock->unix_path) + 1;
			if (path_len > 108) {
				path_len = 108;
			}
			psock_new->unix_path = (char *)kmm_malloc(path_len);
			if (psock_new->unix_path != NULL) {
				strncpy(psock_new->unix_path, psock->unix_path, path_len - 1);
				psock_new->unix_path[path_len - 1] = '\0';
			}
		}
		break;
	default:
		ret = lwip_accept(psock->sock_lwipfd, addr, addrlen);
		if (ret < 0) {
			printf("ERROR: psock_accept() failed: %d\n", ret);
			goto __error_handle;
		}
		lwipfd = ret;
		psock_new->sock_lwipfd = ret;
		break;
	}

	ret = sockfd_allocate(psock_new, oflags);
	if (ret < 0) {
		printf("ERROR: Failed to allocate a socket descriptor\n");
		goto __error_handle;
	}

	return ret;

__error_handle:
	if (lwipfd > 0)
		lwip_close(lwipfd);

	if (psock_new->sock_pafpacket != NULL)
		packet_close(psock_new->sock_pafpacket, NULL);

	/* Free unix_path if allocated */
	if (psock_new->unix_path != NULL) {
		kmm_free(psock_new->unix_path);
		psock_new->unix_path = NULL;
	}

	free(psock_new);
	return ERROR;
}

int bind(int s, const struct sockaddr *name, socklen_t namelen)
{
	struct socket_t *psock = sockfd_socket(s);
	int ret = 0;

	CHECK_NULL_PTR(psock);
	CHECK_NULL_PTR(name);

	if (namelen < sizeof(*name) && psock->family != AF_NETLINK) {
		set_errno(EINVAL);
		return -1;
	}

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_bind(psock->sock_pafpacket, name, namelen);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_bind(psock->sock_netlink, (struct sockaddr *)name, namelen);
		break;
#endif
	case AF_LOCAL:
	{
		const struct sockaddr_un *un_addr = (const struct sockaddr_un *)name;
		struct sockaddr_in in_addr;
		uint16_t port;
		const char *path;
		size_t path_len;

		/* Extract path from sockaddr_un */
		path = unix_socket_extract_path(un_addr, namelen);
		if (!path) {
			set_errno(EINVAL);
			return -1;
		}

		/* Calculate path length (max 108 bytes including null terminator) */
		path_len = strlen(path) + 1;
		if (path_len > 108) {
			path_len = 108;
		}

		/* Allocate port for this path */
		port = unix_socket_allocate_port(path);
		if (port == 0) {
			set_errno(EADDRINUSE);
			return -1;
		}

		/* Allocate and save path for cleanup on close */
		psock->unix_path = (char *)kmm_malloc(path_len);
		if (psock->unix_path == NULL) {
			unix_socket_release_port(path);
			set_errno(ENOMEM);
			return -1;
		}
		strncpy(psock->unix_path, path, path_len - 1);
		psock->unix_path[path_len - 1] = '\0';

		/* Convert to sockaddr_in */
		memset(&in_addr, 0, sizeof(in_addr));
		in_addr.sin_family = AF_INET;
		in_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		in_addr.sin_port = htons(port);

		ret = lwip_bind(psock->sock_lwipfd, (struct sockaddr *)&in_addr, sizeof(in_addr));
		if (ret < 0) {
			/* Bind failed, free allocated path and release port */
			kmm_free(psock->unix_path);
			psock->unix_path = NULL;
			unix_socket_release_port(path);
		}
		break;
	}
	default:
		ret = lwip_bind(psock->sock_lwipfd, name, namelen);
		break;
	}

	return ret;
}

int shutdown(int s, int how)
{
	struct socket_t *psock = sockfd_socket(s);
	int ret = 0;

	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_shutdown(psock->sock_pafpacket, how);
		break;
	case AF_NETLINK:
		printf("netlink_shutdown\n");
		break;
	default:
		ret = lwip_shutdown(psock->sock_lwipfd, how);
		break;
	}
	return ret;
}

int getpeername(int s, struct sockaddr *name, socklen_t *namelen)
{
	struct socket_t *psock = sockfd_socket(s);
	int ret = 0;

	CHECK_NULL_PTR(name);
	CHECK_NULL_PTR(namelen);
	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_getpeername(psock->sock_pafpacket, name, namelen);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_getname(psock->sock_netlink, name, namelen, 1);
		break;
#endif
	default:
		ret = lwip_getpeername(psock->sock_lwipfd, name, namelen);
		break;
	}
	return ret;
}

int getsockname(int s, struct sockaddr *name, socklen_t *namelen)
{
	struct socket_t *psock = sockfd_socket(s);
	int ret = 0;

	CHECK_NULL_PTR(name);
	CHECK_NULL_PTR(namelen);
	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_getsockname(psock->sock_pafpacket, name, namelen);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_getname(psock->sock_netlink, name, namelen, 0);
		break;
#endif
	default:
		ret = lwip_getsockname(psock->sock_lwipfd, name, namelen);
		break;
	}
	return ret;
}

int getsockopt(int s, int level, int optname, void *optval, socklen_t *optlen)
{
	struct socket_t *psock = sockfd_socket(s);
	int ret = 0;

	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_getsockopt(psock->sock_pafpacket, level, optname, optval, optlen);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_getsockopt(psock->sock_netlink, level, optname, optval, optlen);
		break;
#endif
	default:
		ret = lwip_getsockopt(psock->sock_lwipfd, level, optname, optval, optlen);
		break;
	}
	return ret;
}

int setsockopt(int s, int level, int optname, const void *optval,
	       socklen_t optlen)
{
	struct socket_t *psock = sockfd_socket(s);
	int ret = 0;

	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_setsockopt(psock->sock_pafpacket, level, optname, optval, optlen);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_setsockopt(psock->sock_netlink, level, optname, (void *)optval, optlen);
		break;
#endif
	default:
		ret = lwip_setsockopt(psock->sock_lwipfd, level, optname, optval, optlen);
		break;
	}
	return ret;
}

int closesocket(int s)
{
	close(s);
}

int connect(int s, const struct sockaddr *name, socklen_t namelen)
{
	struct socket_t *psock = sockfd_socket(s);
	int ret = 0;

	CHECK_NULL_PTR(name);
	CHECK_NULL_PTR(psock);

	if (namelen < sizeof(*name)) {
		set_errno(EINVAL);
		return -1;
	}

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_connect(psock->sock_pafpacket, name, namelen);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_connect(psock->sock_netlink, (struct sockaddr *)name, namelen, 0);
		break;
#endif
	case AF_LOCAL:
	{
		const struct sockaddr_un *un_addr = (const struct sockaddr_un *)name;
		struct sockaddr_in in_addr;
		uint16_t port;
		const char *path;

		/* Extract path from sockaddr_un */
		path = unix_socket_extract_path(un_addr, namelen);
		if (!path) {
			set_errno(EINVAL);
			return -1;
		}

		/* Find port for this path */
		port = unix_socket_find_port(path);
		if (port == 0) {
			set_errno(ECONNREFUSED);
			return -1;
		}

		/* Convert to sockaddr_in */
		memset(&in_addr, 0, sizeof(in_addr));
		in_addr.sin_family = AF_INET;
		in_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		in_addr.sin_port = htons(port);

		ret = lwip_connect(psock->sock_lwipfd, (struct sockaddr *)&in_addr, sizeof(in_addr));
		break;
	}
	default:
		ret = lwip_connect(psock->sock_lwipfd, name, namelen);
		break;
	}
	return ret;
}

int listen(int s, int backlog)
{
	struct socket_t *psock = sockfd_socket(s);
	int ret = 0;

	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_listen(psock->sock_pafpacket, backlog);
		break;
	case AF_NETLINK:
		printf("netlink listen\n");
		break;
	default:
		ret = lwip_listen(psock->sock_lwipfd, backlog);
		break;
	}
	return ret;
}

ssize_t recv(int s, void *mem, size_t len, int flags)
{
	struct socket_t *psock = sockfd_socket(s);
	ssize_t ret = 0;

	CHECK_NULL_PTR(mem);
	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_recv(psock->sock_pafpacket, mem, len, flags);
		break;
	case AF_NETLINK:
		assert(0);
		break;
	default:
		ret = lwip_recv(psock->sock_lwipfd, mem, len, flags);
		break;
	}
	return ret;
}

ssize_t recvfrom(int s, void *mem, size_t len, int flags, struct sockaddr *from,
		 socklen_t *fromlen)
{
	struct socket_t *psock = sockfd_socket(s);
	ssize_t ret = 0;

	CHECK_NULL_PTR(mem);
	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_recvfrom(psock->sock_pafpacket, mem, len, flags, from, fromlen);
		break;
	case AF_NETLINK:
		assert(0);
		break;
	default:
		ret = lwip_recvfrom(psock->sock_lwipfd, mem, len, flags, from, fromlen);
		break;
	}
	return ret;
}

static int calculate_data_length(const struct msghdr *msg)
{
	int total_length = 0;

	for (int i = 0; i < msg->msg_iovlen; i++) {
		total_length += msg->msg_iov[i].iov_len;
	}

	return total_length;
}

ssize_t recvmsg(int s, struct msghdr *message, int flags)
{
	struct socket_t *psock = sockfd_socket(s);
	ssize_t ret = 0;

	CHECK_NULL_PTR(message);
	CHECK_NULL_PTR(psock);

	if (message->msg_iovlen) {
		CHECK_NULL_PTR(message->msg_iov);
	}

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_recvmsg(psock->sock_pafpacket, message, flags);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_recvmsg(psock->sock_netlink, message, calculate_data_length(message), flags);
		break;
#endif
	default:
		ret = lwip_recvmsg(psock->sock_lwipfd, message, flags);
		break;
	}
	return ret;
}

ssize_t send(int s, const void *dataptr, size_t size, int flags)
{
	struct socket_t *psock = sockfd_socket(s);
	ssize_t ret = 0;

	CHECK_NULL_PTR(dataptr);
	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_send(psock->sock_pafpacket, dataptr, size, flags);
		break;
	case AF_NETLINK:
		printf("netlink send\n");
		assert(0);
		break;
	default:
		ret = lwip_send(psock->sock_lwipfd, dataptr, size, flags);
		break;
	}
	return ret;
}

ssize_t sendmsg(int s, const struct msghdr *message, int flags)
{
	struct socket_t *psock = sockfd_socket(s);
	ssize_t ret = 0;

	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_sendmsg(psock->sock_pafpacket, message, flags);
		break;
#ifdef CONFIG_PREBUILTS_NETLINK
	case AF_NETLINK:
		ret = netlink_sendmsg(psock->sock_netlink, (struct msghdr *)message, calculate_data_length(message));
		break;
#endif
	default:
		ret = lwip_sendmsg(psock->sock_lwipfd, message, flags);
		break;
	}
	return ret;
}

ssize_t sendto(int s, const void *dataptr, size_t size, int flags,
	       const struct sockaddr *to, socklen_t tolen)
{
	struct socket_t *psock = sockfd_socket(s);
	ssize_t ret = 0;

	CHECK_NULL_PTR(dataptr);
	CHECK_NULL_PTR(psock);

	if (to && tolen < sizeof(*to)) {
		set_errno(EINVAL);
		return -1;
	}

	switch (psock->family) {
	case AF_PACKET:
		ret = packet_sendto(psock->sock_pafpacket, dataptr, size, flags, to, tolen);
		break;
	case AF_NETLINK:
		printf("netlink sendto\n");
		assert(0);
		break;
	default:
		ret = lwip_sendto(psock->sock_lwipfd, dataptr, size, flags, to, tolen);
		break;
	}
	return ret;
}

const char *inet_ntop(int af, const void *src, char *dst, socklen_t size)
{
	return lwip_inet_ntop(af, src, dst, size);
}

int inet_pton(int af, const char *src, void *dst)
{
	return lwip_inet_pton(af, src, dst);
}

#ifndef LWIP_INET_ADDR_FUNC
in_addr_t inet_addr(const char *cp)
{
	return ipaddr_addr(cp);
}
#endif

#ifndef LWIP_INET_ATON_FUNC
int inet_aton(const char *cp, struct in_addr *inp)
{
	return ip4addr_aton(cp, (ip4_addr_t *)inp);
}
#endif

#ifndef LWIP_INET_NTOA_FUNC
char *inet_ntoa(struct in_addr in)
{
	return ip4addr_ntoa((const ip4_addr_t *)&(in));
}
#endif

int psock_fstat(int s, struct stat *buf)
{
	struct socket_t *psock = sockfd_socket(s);
	int ret = 0;

	CHECK_NULL_PTR(psock);

	switch (psock->family) {
	case AF_PACKET:
		break;
	case AF_NETLINK:
		break;
	default:
		ret = lwip_socks_fstat(psock->sock_lwipfd, buf);
		break;
	}
	return ret;
}

/**
 * socketpair - create a pair of connected sockets
 * @domain: the protocol family (should be AF_UNIX, but we use AF_INET for RTOS)
 * @type: the communication semantics (SOCK_STREAM, SOCK_DGRAM)
 * @protocol: the protocol to use (usually 0)
 * @sv: array of two integers to hold the socket descriptors
 *
 * Creates a pair of connected sockets. Since RTOS doesn't support AF_UNIX,
 * we implement it using AF_INET loopback sockets.
 *
 * Returns 0 on success, -1 on error with errno set.
 */
int socketpair(int domain, int type, int protocol, int sv[2])
{
	int listener = -1;
	int client = -1;
	int server = -1;
	int result = -1;
	struct sockaddr_in addr;
	socklen_t addrlen;

	if (sv == NULL) {
		set_errno(EINVAL);
		return -1;
	}

	/* For RTOS, we only support SOCK_STREAM and SOCK_SEQPACKET with protocol 0 */
	/* AF_UNIX/AF_LOCAL is not supported, so we use AF_INET loopback instead */
	if (domain != AF_UNIX && domain != AF_LOCAL && domain != AF_INET) {
		set_errno(EAFNOSUPPORT);
		return -1;
	}

	/* Support both SOCK_STREAM and SOCK_SEQPACKET (both behave the same in our implementation) */
	if ((type != SOCK_STREAM && type != SOCK_SEQPACKET) || protocol != 0) {
		set_errno(EOPNOTSUPP);
		return -1;
	}

	/* Create listener socket */
	listener = socket(AF_INET, SOCK_STREAM, 0);
	if (listener < 0) {
		return -1;
	}

	/* Bind to loopback address with port 0 (let system choose port) */
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0;

	if (bind(listener, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		goto cleanup;
	}

	if (listen(listener, 1) < 0) {
		goto cleanup;
	}

	/* Get the actual address and port */
	addrlen = sizeof(addr);
	if (getsockname(listener, (struct sockaddr *)&addr, &addrlen) < 0) {
		goto cleanup;
	}

	/* Create client socket */
	client = socket(AF_INET, SOCK_STREAM, 0);
	if (client < 0) {
		goto cleanup;
	}

	/* Connect to listener */
	if (connect(client, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		goto cleanup;
	}

	/* Accept connection */
	server = accept(listener, NULL, NULL);
	if (server < 0) {
		goto cleanup;
	}

	/* Success - close listener and return the two connected sockets */
	close(listener);
	sv[0] = client;
	sv[1] = server;
	return 0;

cleanup:
	if (listener >= 0) {
		close(listener);
	}
	if (result != 0) {
		if (client >= 0) {
			close(client);
		}
		if (server >= 0) {
			close(server);
		}
	}
	return -1;
}

#endif /* !LWIP_COMPAT_SOCKETS */
#endif /* LOSCFG_NET_LWIP_SACK */
