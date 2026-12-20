/* SPDX-License-Identifier: MIT-0 */
/* A DHCPv4 client (RFC 2131/2132): DISCOVER, OFFER, REQUEST, ACK. Packets are UDP payloads; the link carries them. */
#ifndef SXR_DHCP_H
#define SXR_DHCP_H
#include "link.h"

#define DHCP_DISCOVER 1
#define DHCP_OFFER 2
#define DHCP_REQUEST 3
#define DHCP_ACK 5
#define DHCP_NAK 6
#define DHCP_MAX 576

struct dhcp_reply {
	int type;
	uint32_t yiaddr, server, mask, router, dns, lease_s;   /* network order */
};

size_t dhcp_build(uint8_t *out, size_t cap, int type, uint32_t xid, const uint8_t mac[6], uint32_t want_ip,
    uint32_t server);
/* 0 when the packet is a reply to xid for mac with a message type; -1 for anything else */
int dhcp_parse(const uint8_t *p, size_t len, uint32_t xid, const uint8_t mac[6], struct dhcp_reply *r);
/* the whole exchange over the link; retries; 0 and the configuration, or -1 */
int dhcp_run(const struct link_ops *l, uint32_t xid, struct ip_config *out, const char **why);
#endif
