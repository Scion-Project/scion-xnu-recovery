/* SPDX-License-Identifier: MIT-0 */
/* The DHCP client against a pretend server on a pretend link: the exchange, the parser's refusals, NAK and silence. */
#include "check.h"
#include "../net/dhcp.h"
#include <arpa/inet.h>

static const uint8_t MAC[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };

struct fake {
	int mode;               /* 0 normal, 1 silent, 2 NAK the first REQUEST, 3 noise before the offer, 4 no mask */
	int naks, discovers, requests;
	uint8_t q[4][DHCP_MAX + 64];
	size_t ql[4];
	int nq;
	struct ip_config got;
	int configured;
};

static size_t reply(uint8_t *o, int type, uint32_t xid, const uint8_t mac[6], int mask)
{
	memset(o, 0, 300);
	o[0] = 2, o[1] = 1, o[2] = 6;
	o[4] = (uint8_t)(xid >> 24), o[5] = (uint8_t)(xid >> 16), o[6] = (uint8_t)(xid >> 8), o[7] = (uint8_t)xid;
	uint32_t a = inet_addr("192.168.1.47");
	if (type != DHCP_NAK) memcpy(o + 16, &a, 4);
	memcpy(o + 28, mac, 6);
	o[236] = 99, o[237] = 130, o[238] = 83, o[239] = 99;
	size_t n = 240;
	uint32_t s = inet_addr("192.168.1.1"), m = inet_addr("255.255.255.0"), d = inet_addr("192.168.1.1");
	o[n++] = 53, o[n++] = 1, o[n++] = (uint8_t)type;
	o[n++] = 0;     /* a pad, which the parser must skip */
	o[n++] = 54, o[n++] = 4; memcpy(o + n, &s, 4); n += 4;
	if (mask) { o[n++] = 1, o[n++] = 4; memcpy(o + n, &m, 4); n += 4; }
	o[n++] = 3, o[n++] = 4; memcpy(o + n, &s, 4); n += 4;
	o[n++] = 6, o[n++] = 4; memcpy(o + n, &d, 4); n += 4;
	o[n++] = 51, o[n++] = 4, o[n++] = 0, o[n++] = 0, o[n++] = 0x0e, o[n++] = 0x10;
	o[n++] = 255;
	return 300;
}

static uint32_t xid_of(const uint8_t *p) { return (uint32_t)p[4] << 24 | (uint32_t)p[5] << 16 | (uint32_t)p[6] << 8 | p[7]; }
static int mac_of(void *c, uint8_t o[6]) { (void)c; memcpy(o, MAC, 6); return 0; }

static int send_(void *c, const uint8_t *p, size_t n)
{
	struct fake *f = c;
	struct dhcp_reply r;
	int type = 0;
	(void)r;
	for (size_t i = 240; i + 2 < n; i += 2 + p[i + 1]) if (p[i] == 53) { type = p[i + 2]; break; }
	if (n < 300 || p[0] != 1 || p[10] != 0x80 || memcmp(p + 28, MAC, 6) != 0) return 0;  /* ignored */
	if (f->mode == 1) return 0;
	uint32_t x = xid_of(p);
	if (type == DHCP_DISCOVER) {
		f->discovers++;
		if (f->mode == 3) {
			static const uint8_t other[6] = { 9, 9, 9, 9, 9, 9 };
			f->ql[f->nq] = reply(f->q[f->nq], DHCP_OFFER, x, other, 1); f->nq++;           /* someone else's */
			f->ql[f->nq] = reply(f->q[f->nq], DHCP_OFFER, x + 7, MAC, 1); f->nq++;         /* a stale xid */
		}
		f->ql[f->nq] = reply(f->q[f->nq], DHCP_OFFER, x, MAC, f->mode != 4); f->nq++;
	} else if (type == DHCP_REQUEST) {
		f->requests++;
		int nak = f->mode == 2 && f->naks++ == 0;
		f->ql[f->nq] = reply(f->q[f->nq], nak ? DHCP_NAK : DHCP_ACK, x, MAC, f->mode != 4); f->nq++;
	}
	return 0;
}

static long recv_(void *c, uint8_t *b, size_t cap, int t)
{
	struct fake *f = c;
	(void)t;
	if (!f->nq) return 0;
	size_t n = f->ql[0] < cap ? f->ql[0] : cap;
	memcpy(b, f->q[0], n);
	memmove(f->q, f->q + 1, sizeof(f->q[0]) * 3);
	memmove(f->ql, f->ql + 1, sizeof(f->ql[0]) * 3);
	f->nq--;
	return (long)n;
}

static int run(int mode, struct fake *f, struct ip_config *c, const char **why)
{
	memset(f, 0, sizeof(*f));
	f->mode = mode;
	struct link_ops l = { .ctx = f, .mac = mac_of, .dhcp_send = send_, .dhcp_recv = recv_ };
	memset(c, 0, sizeof(*c));
	*why = 0;
	return dhcp_run(&l, 0x5c10d000, c, why);
}

int main(void)
{
	struct fake f;
	struct ip_config c;
	const char *why;

	CHECK(run(0, &f, &c, &why) == 0);
	CHECK(c.addr == inet_addr("192.168.1.47") && c.mask == inet_addr("255.255.255.0"));
	CHECK(c.router == inet_addr("192.168.1.1") && c.dns == inet_addr("192.168.1.1") && c.lease_s == 3600);
	CHECK(f.discovers == 1 && f.requests == 1);

	CHECK(run(1, &f, &c, &why) == -1 && why && strstr(why, "no DHCP server"));
	CHECK(run(2, &f, &c, &why) == 0 && f.discovers == 2 && f.requests == 2);       /* NAK: start over */
	CHECK(run(3, &f, &c, &why) == 0 && c.addr == inet_addr("192.168.1.47"));      /* others' replies dropped */
	CHECK(run(4, &f, &c, &why) == -1 && why && strstr(why, "mask"));

	/* the parser on its own */
	uint8_t p[400], q[DHCP_MAX];
	struct dhcp_reply r;
	size_t n = reply(p, DHCP_ACK, 42, MAC, 1);
	CHECK(dhcp_parse(p, n, 42, MAC, &r) == 0 && r.type == DHCP_ACK);
	CHECK(dhcp_parse(p, n, 43, MAC, &r) == -1);                    /* another exchange */
	CHECK(dhcp_parse(p, 240, 42, MAC, &r) == -1);                  /* too short */
	p[236] = 0;
	CHECK(dhcp_parse(p, n, 42, MAC, &r) == -1);                    /* no magic cookie */
	n = reply(p, DHCP_ACK, 42, MAC, 1);
	p[0] = 1;
	CHECK(dhcp_parse(p, n, 42, MAC, &r) == -1);                    /* a request, not a reply */
	n = reply(p, DHCP_ACK, 42, MAC, 1);
	p[241] = 200;                                                  /* an option running off the end */
	CHECK(dhcp_parse(p, 250, 42, MAC, &r) == -1);
	n = reply(p, DHCP_ACK, 42, MAC, 1);
	memset(p + 16, 0, 4);
	CHECK(dhcp_parse(p, n, 42, MAC, &r) == -1);                    /* an ACK with no address */

	/* what we send */
	n = dhcp_build(q, sizeof(q), DHCP_REQUEST, 7, MAC, inet_addr("10.0.0.5"), inet_addr("10.0.0.1"));
	CHECK(n == 300 && q[0] == 1 && q[10] == 0x80 && xid_of(q) == 7 && !memcmp(q + 28, MAC, 6));
	CHECK(q[240] == 53 && q[242] == DHCP_REQUEST);
	CHECK(dhcp_build(q, 100, DHCP_DISCOVER, 7, MAC, 0, 0) == 0);
	return CHECK_DONE("test_dhcp");
}
