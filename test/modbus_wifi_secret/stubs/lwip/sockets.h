#pragma once
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

#ifndef PF_INET
#define PF_INET AF_INET
#endif
#ifndef PF_INET6
#define PF_INET6 AF_INET6
#endif
#ifndef IPPROTO_IP
#define IPPROTO_IP 0
#endif
#ifndef IPPROTO_IPV6
#define IPPROTO_IPV6 41
#endif
#ifndef SOCK_DGRAM
#define SOCK_DGRAM 2
#endif
#ifndef SOL_SOCKET
#define SOL_SOCKET 1
#endif
#ifndef SO_RCVTIMEO
#define SO_RCVTIMEO 20
#endif
#ifndef SO_REUSEADDR
#define SO_REUSEADDR 2
#endif
#ifndef SHUT_RDWR
#define SHUT_RDWR 2
#endif
#ifndef INADDR_ANY
#define INADDR_ANY ((in_addr_t)0)
#endif
#ifndef INADDR_BROADCAST
#define INADDR_BROADCAST ((in_addr_t)0xffffffff)
#endif

/* ESP-IDF lwIP names a BSD field that Linux omits. Compile-only stand-in. */
#define sin_len sin_zero[0]

typedef uint16_t u16_t;
typedef uint32_t u32_t;

static inline char *inet_ntoa_r(uint32_t addr, char *buf, int buflen)
{
    (void)addr; (void)buflen;
    if (buf && buflen > 0) buf[0] = 0;
    return buf;
}
static inline char *inet6_ntoa_r(struct in6_addr addr, char *buf, int buflen)
{
    (void)addr; (void)buflen;
    if (buf && buflen > 0) buf[0] = 0;
    return buf;
}

/* ESP-IDF lwIP names the glibc v6 address union `un`. */
#define un __in6_u
