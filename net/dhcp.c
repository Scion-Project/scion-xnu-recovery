/* SPDX-License-Identifier: MIT-0 */
#include "dhcp.h"
#include <string.h>

static const uint8_t COOKIE[4] = { 99, 130, 83, 99 };

static void be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
/* an address kept in network order inside a uint32_t, whatever the host's order */
static void put_addr(uint8_t *p, uint32_t netorder) { memcpy(p, &netorder, 4); }
static uint32_t get_addr(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

size_t dhcp_build(uint8_t *o, size_t cap, int type, uint32_t xid, const uint8_t mac[6], uint32_t want, uint32_t server)
{
	if (cap < 300) {
		return 0;
	}
	memset(o, 0, 300);
	o[0] = 1;                       /* BOOTREQUEST */
	o[1] = 1;                       /* Ethernet */
	o[2] = 6;
	be32(o + 4, xid);
	o[10] = 0x80;                   /* broadcast replies: there is no address yet */
	memcpy(o + 28, mac, 6);
	memcpy(o + 236, COOKIE, 4);
	size_t n = 240;
	o[n++] = 53, o[n++] = 1, o[n++] = (uint8_t)type;
	o[n++] = 61, o[n++] = 7, o[n++] = 1;    /* client identifier: the MAC */
	memcpy(o + n, mac, 6);
	n += 6;
	if (type == DHCP_REQUEST) {
		o[n++] = 50, o[n++] = 4;
		put_addr(o + n, want);
		n += 4;
		o[n++] = 54, o[n++] = 4;
		put_addr(o + n, server);
		n += 4;
	}
	o[n++] = 55, o[n++] = 3, o[n++] = 1, o[n++] = 3, o[n++] = 6;   /* mask, router, DNS */
	o[n++] = 12, o[n++] = 5;
	memcpy(o + n, "scion", 5);
	n += 5;
	o[n++] = 255;
	return n < 300 ? 300 : n;
}

int dhcp_parse(const uint8_t *p, size_t len, uint32_t xid, const uint8_t mac[6], struct dhcp_reply *r)
{
	memset(r, 0, sizeof(*r));
	if (len < 241 || p[0] != 2 || p[1] != 1 || p[2] != 6 || rd32(p + 4) != xid || memcmp(p + 28, mac, 6) != 0 ||
	    memcmp(p + 236, COOKIE, 4) != 0) {
		return -1;
	}
	r->yiaddr = get_addr(p + 16);
	for (size_t i = 240; i < len;) {
		uint8_t code = p[i];
		if (code == 0) {
			i++;
			continue;
		}
		if (code == 255) {
			break;
		}
		if (i + 2 > len || i + 2 + p[i + 1] > len) {
			return -1;
		}
		uint8_t l = p[i + 1];
		const uint8_t *v = p + i + 2;
		if (code == 53 && l == 1) r->type = v[0];
		else if (code == 54 && l == 4) r->server = get_addr(v);
		else if (code == 1 && l == 4) r->mask = get_addr(v);
		else if (code == 3 && l >= 4) r->router = get_addr(v);
		else if (code == 6 && l >= 4) r->dns = get_addr(v);
		else if (code == 51 && l == 4) r->lease_s = rd32(v);
		i += 2 + (size_t)l;
	}
	if (r->type != DHCP_OFFER && r->type != DHCP_ACK && r->type != DHCP_NAK) {
		return -1;
	}
	if (r->type != DHCP_NAK && (r->yiaddr == 0 || r->yiaddr == 0xffffffffu)) {
		return -1;
	}
	return 0;
}

/* wait for a reply of the type wanted (or a NAK) to xid; others are dropped */
static int await(const struct link_ops *l, uint32_t xid, const uint8_t mac[6], int want, struct dhcp_reply *r)
{
	uint8_t buf[1500];
	for (int i = 0; i < 16; i++) {
		long n = l->dhcp_recv(l->ctx, buf, sizeof(buf), 1500);
		if (n <= 0) {
			return -1;
		}
		if (dhcp_parse(buf, (size_t)n, xid, mac, r) == 0 && (r->type == want || r->type == DHCP_NAK)) {
			return 0;
		}
	}
	return -1;
}

int dhcp_run(const struct link_ops *l, uint32_t xid, struct ip_config *out, const char **why)
{
	uint8_t mac[6], pkt[DHCP_MAX];
	struct dhcp_reply offer, ack;

	if (l->mac(l->ctx, mac) != 0) {
		*why = "the Wi-Fi interface has no MAC address";
		return -1;
	}
	for (int attempt = 0; attempt < 4; attempt++, xid++) {
		size_t n = dhcp_build(pkt, sizeof(pkt), DHCP_DISCOVER, xid, mac, 0, 0);
		if (l->dhcp_send(l->ctx, pkt, n) != 0 || await(l, xid, mac, DHCP_OFFER, &offer) != 0 || offer.type != DHCP_OFFER) {
			continue;
		}
		n = dhcp_build(pkt, sizeof(pkt), DHCP_REQUEST, xid, mac, offer.yiaddr, offer.server);
		if (l->dhcp_send(l->ctx, pkt, n) != 0 || await(l, xid, mac, DHCP_ACK, &ack) != 0) {
			continue;
		}
		if (ack.type == DHCP_NAK || ack.yiaddr != offer.yiaddr) {
			continue;       /* start over */
		}
		out->addr = ack.yiaddr;
		out->mask = ack.mask ? ack.mask : offer.mask;
		out->router = ack.router ? ack.router : offer.router;
		out->dns = ack.dns;
		out->lease_s = ack.lease_s;
		if (out->mask == 0) {
			*why = "the DHCP server gave no subnet mask";
			return -1;
		}
		return 0;
	}
	*why = "no DHCP server answered (four tries)";
	return -1;
}
