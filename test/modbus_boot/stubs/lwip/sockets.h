#pragma once
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/select.h>
#include <unistd.h>
#include <strings.h>
#ifndef SHUT_RDWR
#define SHUT_RDWR 2
#endif
#ifndef IPPROTO_IP
#define IPPROTO_IP 0
#endif
#ifndef IPPROTO_IPV6
#define IPPROTO_IPV6 41
#endif
#ifndef SOCK_STREAM
#define SOCK_STREAM 1
#endif
#ifndef SOCK_DGRAM
#define SOCK_DGRAM 2
#endif
/* lwIP sockaddr_in has sin_len; Linux names the pad sin_zero. */
#define sin_len sin_zero[0]
typedef uint8_t u8_t;
typedef uint16_t u16_t;
typedef uint32_t u32_t;
/* Call sites pass either struct in_addr or its s_addr word. */
static inline char* host_inet_ntoa_r(const void* addr, size_t n, char* buf, int buflen) {
    (void)addr; (void)n; if (buf && buflen > 0) buf[0] = 0; return buf;
}
#define inet_ntoa_r(addr, buf, buflen) host_inet_ntoa_r(&(addr), sizeof(addr), (buf), (int)(buflen))
static inline char* host_inet6_ntoa_r(char* buf, int buflen) {
    if (buf && buflen > 0) buf[0] = 0; return buf;
}
#define inet6_ntoa_r(addr, buf, buflen) host_inet6_ntoa_r((buf), (int)(buflen))
