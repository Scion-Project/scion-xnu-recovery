/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_NET_IF_H
#define SXR_NET_IF_H
#include <sys/socket.h>
#include <sys/ioctl.h>
#define IFNAMSIZ 16
struct ifreq { char ifr_name[IFNAMSIZ]; union { struct sockaddr ifru_addr; short ifru_flags; int ifru_mtu; void *ifru_data; } ifr_u; };
struct ifaliasreq { char ifra_name[IFNAMSIZ]; struct sockaddr ifra_addr, ifra_broadaddr, ifra_mask; };
#define IFF_UP 0x1
#define SIOCSIFFLAGS _IOW('i', 16, struct ifreq)
#define SIOCGIFFLAGS _IOWR('i', 17, struct ifreq)
#define SIOCAIFADDR _IOW('i', 26, struct ifaliasreq)
#endif
