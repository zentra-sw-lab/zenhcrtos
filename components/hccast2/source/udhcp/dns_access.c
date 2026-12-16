#include "dns_access.h"
#include <arpa/inet.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/ip_icmp.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#define NETWORK_NAME "eth0"
#define PING_OVERTIME 10 * 1000      // second
#define PING_REPLY_OVERTIME 3 * 1000 // second

#define PACKET_SIZE 64
#define MAX_WAIT_TIME 2
#define MAX_NO_PACKETS 4

#if 0
#define DNS_ACCESS_DBG printf
#else
#define DNS_ACCESS_DBG(...) \
    do                      \
    {                       \
    } while (0)
#endif

#define DNS_IP_CNTS (sizeof(dns_ip) / sizeof(dns_ip[0]))

static char *dns_ip[] = {"223.5.5.5", "114.114.114.114", "8.8.8.8"};
static int ping_seq;

typedef enum dns_access_status
{
    NETWORK_PING_IDLE,
    NETWORK_PING_RUNNING,
    NETWORK_PING_OVERTIME,
    NETWORK_PING_FAIL,
    NETWORK_PING_SUCCESS,
} dns_access_status;

struct dns_access
{
    int fd[DNS_IP_CNTS];
    dns_access_status status;
    int overtime;
    struct timeval start_time;
    struct timeval send_time;
    int ping_dns_ok;
};

static unsigned short calculateChecksum(unsigned short *addr, int len)
{
    unsigned int sum = 0;
    unsigned short answer = 0;
    unsigned short *w = addr;
    int nleft = len;

    while (nleft > 1)
    {
        sum += *w++;
        nleft -= 2;
    }

    if (nleft == 1)
    {
        *(unsigned char *)(&answer) = *(unsigned char *)w;
        sum += answer;
    }

    sum = (sum >> 16) + (sum & 0xffff);
    sum += (sum >> 16);
    answer = ~sum;

    return answer;
}

static int sendPingRequest(int sockfd, struct sockaddr_in *dest_addr, int seq)
{
    char buffer[PACKET_SIZE];
    struct icmp *icmp_packet;
    struct timeval start_time;
    int icmp_packet_len;

    icmp_packet = (struct icmp *)buffer;
    memset(icmp_packet, 0, sizeof(struct icmp));

    icmp_packet->icmp_type = ICMP_ECHO;
    icmp_packet->icmp_code = 0;
    icmp_packet->icmp_id = getpid();
    icmp_packet->icmp_seq = seq;
    gettimeofday(&start_time, NULL);
    memcpy(buffer + sizeof(struct icmp), &start_time, sizeof(struct timeval));
    icmp_packet_len = sizeof(struct icmp) + sizeof(struct timeval);

    icmp_packet->icmp_cksum = calculateChecksum((unsigned short *)icmp_packet, icmp_packet_len);

    if (sendto(sockfd, buffer, icmp_packet_len, 0, (struct sockaddr *)dest_addr, sizeof(struct sockaddr)) == -1)
    {
        perror("sendto");
        return -1;
    }

    return 0;
}

static int receivePingReply(struct dns_access *p, struct sockaddr_in *src_addr, int seq, long *rtt, int overtime)
{
    char buffer[PACKET_SIZE];
    struct ip *ip_packet = (struct ip *)buffer;
    struct icmp *icmp_packet;
    struct timeval start_time, end_time;
    int ip_header_len, /*ip_packet_len,*/ icmp_packet_len;
    uint32_t i = 0;
    int max_fd = -1;
    int reply_ok = 0;

    gettimeofday(&start_time, NULL);

    fd_set readfds;
    int select_result;
    struct timeval timeout;

    FD_ZERO(&readfds);
    for (i = 0; i < DNS_IP_CNTS; i++)
    {
        if (p->fd[i] > 0)
        {
            FD_SET(p->fd[i], &readfds);
            if (p->fd[i] > max_fd)
                max_fd = p->fd[i];
        }
    }

    timeout.tv_sec = 0;
    timeout.tv_usec = overtime * 1000;

    DNS_ACCESS_DBG("max_fd: %d\n", max_fd);
    select_result = select(max_fd + 1, &readfds, NULL, NULL, &timeout);

    if (select_result == -1)
    {
        perror("ping select");
        return -1;
    }
    else if (select_result == 0)
    {
        gettimeofday(&end_time, NULL);

        if (end_time.tv_sec - start_time.tv_sec >= MAX_WAIT_TIME)
        {
            return 1;
        }
        return 0;
    }

    for (i = 0; i < DNS_IP_CNTS; i++)
    {
        if (FD_ISSET(p->fd[i], &readfds))
        {
            int recv_len = recvfrom(p->fd[i], buffer, PACKET_SIZE, 0, NULL, NULL);
            gettimeofday(&end_time, NULL);

            ip_header_len = ip_packet->ip_hl << 2;
            // ip_packet_len = ntohs(ip_packet->ip_len);
            icmp_packet = (struct icmp *)(buffer + ip_header_len);
            icmp_packet_len = recv_len - ip_header_len;

            if (icmp_packet->icmp_type == ICMP_ECHOREPLY && icmp_packet->icmp_id == getpid())
            {
                DNS_ACCESS_DBG("ping success. icmp_packet->icmp_seq: %d\n", icmp_packet->icmp_seq);
                if (rtt)
                    *rtt = (end_time.tv_sec - start_time.tv_sec) * 1000 + (end_time.tv_usec - start_time.tv_usec) / 1000;
                if (src_addr)
                    DNS_ACCESS_DBG("[%d]from %s Reply: packet=%d time=%ldms ttl=%d\n", seq, inet_ntoa(src_addr->sin_addr), icmp_packet_len, *rtt, ip_packet->ip_ttl);
                reply_ok = 1;
            }
        }
    }

    return reply_ok;
}

static int get_ip_address(const char *interface, char *ip_address)
{
    struct ifreq ifr;
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0)
    {
        perror("Socket creation failed");
        return -1;
    }

    strncpy(ifr.ifr_name, interface, IFNAMSIZ - 1);
    if (ioctl(sock, SIOCGIFADDR, &ifr) < 0)
    {
        perror("IOCTL error");
        close(sock);
        return -1;
    }

    close(sock);
    struct sockaddr_in *addr = (struct sockaddr_in *)&ifr.ifr_addr;
    strcpy(ip_address, inet_ntoa(addr->sin_addr));
    return 0;
}

static int create_socket(char *interface_ip, char *dns_ip)
{
    int ret = -1;
    char *addr = (char *)dns_ip;
    struct sockaddr_in server, local;

    if (addr == NULL)
    {
        return ret;
    }

    int sockfd = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (sockfd < 0)
    {
        perror("socket");
        return ret;
    }

    // Set the local binding address
    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_port = 0; // Randomly select the local port
    inet_pton(AF_INET, interface_ip, &local.sin_addr);

    // Bind a socket to the specified network interface
    if (bind(sockfd, (struct sockaddr *)&local, sizeof(local)) < 0)
    {
        perror("Bind failed");
        close(sockfd);
        return -1;
    }

    return sockfd;
}

void *dns_access_init(void)
{
    uint32_t i;
    char interface_ip[INET_ADDRSTRLEN];
    struct dns_access *p = calloc(1, sizeof(struct dns_access));
    p->status = NETWORK_PING_IDLE;
    if (get_ip_address(NETWORK_NAME, interface_ip))
    {
        free(p);
        printf("Get Ip fail.\n");
        return NULL;
    }

    DNS_ACCESS_DBG("interface_ip: %s\n", interface_ip);

    for (i = 0; i < DNS_IP_CNTS; i++)
    {
        p->fd[i] = create_socket(interface_ip, dns_ip[i]);
        if (p->fd[i] <= 0)
        {
            printf("%s:%d:create socket error.\n", __func__, __LINE__);
            goto fail;
        }
    }

    return p;
fail:
    if (p)
    {
        for (i = 0; i < DNS_IP_CNTS; i++)
        {
            if (p->fd[i] > 0)
            {
                close(p->fd[i]);
            }
        }
        free(p);
    }
    return NULL;
}

static int recreate_sock(struct dns_access *p)
{
    uint32_t i;
    char interface_ip[INET_ADDRSTRLEN];
    if (get_ip_address(NETWORK_NAME, interface_ip))
    {
        printf("Get Ip fail.\n");
        return -1;
    }

    DNS_ACCESS_DBG("interface_ip: %s\n", interface_ip);

    for (i = 0; i < DNS_IP_CNTS; i++)
    {
        if (p->fd[i] > 0)
        {
            close(p->fd[i]);
        }
        p->fd[i] = create_socket(interface_ip, dns_ip[i]);
        if (p->fd[i] <= 0)
        {
            printf("%s:%d:create socket error.\n", __func__, __LINE__);
            goto fail;
        }
    }

    return 0;
fail:
    if (p)
    {
        for (i = 0; i < DNS_IP_CNTS; i++)
        {
            if (p->fd[i] > 0)
            {
                close(p->fd[i]);
            }
        }
    }
    return -1;
}

void dns_access_deinit(void *arg)
{
    uint32_t i;
    struct dns_access *p = (struct dns_access *)arg;
    if (p)
    {
        for (i = 0; i < DNS_IP_CNTS; i++)
        {
            if (p->fd[i] > 0)
            {
                close(p->fd[i]);
            }
        }
        free(p);
    }
}

int dns_access_detect(void *arg, int overtime)
{
    int ret = 0;
    uint32_t i = 0;
    struct timeval cur;
    struct sockaddr_in dest;
    struct dns_access *p = (struct dns_access *)arg;
    if (p == NULL)
        return 0;

    gettimeofday(&cur, NULL);
    if (p->send_time.tv_sec == 0 || (p->send_time.tv_sec * 1000 + p->send_time.tv_usec / 1000 + PING_OVERTIME) < (cur.tv_sec * 1000 + cur.tv_usec / 1000))
    {
        if (recreate_sock(p) != 0)
        {
            return 0;
        }
        for (i = 0; i < DNS_IP_CNTS; i++)
        {
            memset(&dest, 0, sizeof(dest));
            dest.sin_family = AF_INET;
            dest.sin_addr.s_addr = inet_addr(dns_ip[i]);
            sendPingRequest(p->fd[i], &dest, ping_seq++);
        }
        memcpy(&p->send_time, &cur, sizeof(cur));
        p->status = NETWORK_PING_RUNNING;
    }

    if (p->status == NETWORK_PING_RUNNING)
    {
        ret = receivePingReply(p, NULL, ping_seq, NULL, overtime);
        DNS_ACCESS_DBG("ret: %d, p->ping_dns_ok: %d\n", ret, p->ping_dns_ok);
        if (ret == 1)
        {
            if (ret != p->ping_dns_ok)
            {
                ret = 1;
                p->ping_dns_ok = ret;
            }
            p->status = NETWORK_PING_SUCCESS;
        }
        else if ((p->send_time.tv_sec * 1000 + p->send_time.tv_usec / 1000 + PING_REPLY_OVERTIME) < (cur.tv_sec * 1000 + cur.tv_usec / 1000))
        {
            DNS_ACCESS_DBG("ret: %d, receive ping reply overtime.\n", ret);
            if (p->ping_dns_ok != 0)
                ret = 1;
            p->ping_dns_ok = 0;
            p->status = NETWORK_PING_OVERTIME;
        }
    }

    return ret;
}

int dns_access_get_status(void *arg)
{
    struct dns_access *p = (struct dns_access *)arg;
    if (!p)
        return 0;
    DNS_ACCESS_DBG("%s: p->ping_dns_ok: %d\n", __func__, p->ping_dns_ok);
    return p->ping_dns_ok;
}
