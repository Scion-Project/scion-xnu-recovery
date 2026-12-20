/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_NETINET_IN_H
#define SXR_NETINET_IN_H
#include <sys/socket.h>
struct in_addr { uint32_t s_addr; };
struct sockaddr_in { uint8_t sin_len, sin_family; uint16_t sin_port; struct in_addr sin_addr; char sin_zero[8]; };
#define IPPROTO_IP 0
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
#define IP_BOUND_IF 25 /* Darwin: send and receive on this interface (its index) */
#define INADDR_ANY 0u
#define INADDR_BROADCAST 0xffffffffu
static inline uint16_t htons(uint16_t v) { return (uint16_t)(v << 8 | v >> 8); }
static inline uint16_t ntohs(uint16_t v) { return htons(v); }
static inline uint32_t htonl(uint32_t v) { return __builtin_bswap32(v); }
static inline uint32_t ntohl(uint32_t v) { return __builtin_bswap32(v); }
#endif
