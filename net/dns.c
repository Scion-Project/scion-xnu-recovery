/* SPDX-License-Identifier: MIT-0 */
#include "dns.h"
#include <string.h>

int dns_is_ipv4(const char *s, uint32_t *addr)
{
	uint8_t b[4];
	for (int i = 0; i < 4; i++) {
		unsigned v = 0, d = 0;
		while (*s >= '0' && *s <= '9' && d < 4) {
			v = v * 10 + (unsigned)(*s++ - '0'), d++;
		}
		if (d == 0 || d > 3 || v > 255 || (i < 3 && *s++ != '.')) {
			return 0;
		}
		b[i] = (uint8_t)v;
	}
	if (*s) {
		return 0;
	}
	memcpy(addr, b, 4);
	return 1;
}

size_t dns_query(uint8_t *o, size_t cap, uint16_t id, const char *host)
{
	size_t hl = strlen(host), n = 12;
	if (hl == 0 || hl > 253 || cap < 12 + hl + 2 + 4) {
		return 0;
	}
	memset(o, 0, 12);
	o[0] = (uint8_t)(id >> 8), o[1] = (uint8_t)id;
	o[2] = 0x01;                    /* recursion desired */
	o[5] = 1;                       /* one question */
	for (const char *p = host; *p;) {
		const char *dot = strchr(p, '.');
		size_t l = dot ? (size_t)(dot - p) : strlen(p);
		if (l == 0 || l > 63) {
			return 0;
		}
		o[n++] = (uint8_t)l;
		memcpy(o + n, p, l);
		n += l;
		p += l;
		if (*p == '.') {
			p++;
			if (!*p) {
				break;  /* a trailing dot */
			}
		}
	}
	o[n++] = 0;
	o[n++] = 0, o[n++] = 1;         /* A */
	o[n++] = 0, o[n++] = 1;         /* IN */
	return n;
}

/* past a name at p[i]: labels or a pointer; -1 when it runs off the end */
static long skip_name(const uint8_t *p, size_t len, size_t i)
{
	for (int guard = 0; guard < 128; guard++) {
		if (i >= len) {
			return -1;
		}
		uint8_t l = p[i];
		if (l == 0) {
			return (long)i + 1;
		}
		if ((l & 0xc0) == 0xc0) {
			return i + 2 <= len ? (long)i + 2 : -1;
		}
		if (l & 0xc0) {
			return -1;
		}
		i += 1 + (size_t)l;
	}
	return -1;
}

int dns_answer(const uint8_t *p, size_t len, uint16_t id, uint32_t *addr)
{
	if (len < 12 || (p[0] << 8 | p[1]) != id || !(p[2] & 0x80) || (p[3] & 0x0f) != 0) {
		return -1;      /* not ours, not a response, or an error (NXDOMAIN and kin) */
	}
	unsigned qd = (unsigned)(p[4] << 8 | p[5]), an = (unsigned)(p[6] << 8 | p[7]);
	long i = 12;
	for (unsigned q = 0; q < qd; q++) {
		if ((i = skip_name(p, len, (size_t)i)) < 0 || (size_t)i + 4 > len) {
			return -1;
		}
		i += 4;
	}
	for (unsigned a = 0; a < an; a++) {
		if ((i = skip_name(p, len, (size_t)i)) < 0 || (size_t)i + 10 > len) {
			return -1;
		}
		unsigned type = (unsigned)(p[i] << 8 | p[i + 1]), cls = (unsigned)(p[i + 2] << 8 | p[i + 3]);
		size_t rl = (size_t)(p[i + 8] << 8 | p[i + 9]);
		i += 10;
		if ((size_t)i + rl > len) {
			return -1;
		}
		if (type == 1 && cls == 1 && rl == 4) {
			memcpy(addr, p + i, 4);
			return 0;
		}
		i += (long)rl;  /* a CNAME and the like: the A record follows */
	}
	return -1;
}
