/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_SYS_SOCKET_H
#define SXR_SYS_SOCKET_H
#include <sys/types.h>
struct sockaddr { uint8_t sa_len, sa_family; char sa_data[14]; };
#define AF_UNSPEC 0
#define AF_INET 2
#define AF_ROUTE 17
#define AF_LINK 18
#define PF_ROUTE AF_ROUTE
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_RAW 3
#define SOL_SOCKET 0xffff
#define SO_REUSEADDR 0x0004
#define SO_BROADCAST 0x0020
#define SO_RCVTIMEO 0x1006
#define SO_SNDTIMEO 0x1005
#define SO_ERROR 0x1007
#define MSG_DONTWAIT 0x80
int socket(int domain, int type, int proto);
int connect(int s, const struct sockaddr *a, socklen_t l);
int bind(int s, const struct sockaddr *a, socklen_t l);
int setsockopt(int s, int level, int name, const void *v, socklen_t l);
ssize_t sendto(int s, const void *b, size_t n, int flags, const struct sockaddr *a, socklen_t l);
int getsockopt(int s, int level, int name, void *v, socklen_t *l);
ssize_t recvfrom(int s, void *b, size_t n, int flags, struct sockaddr *a, socklen_t *l);
#endif
