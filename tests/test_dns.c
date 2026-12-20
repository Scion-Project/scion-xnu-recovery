/* SPDX-License-Identifier: MIT-0 */
#include "check.h"
#include "../net/dns.h"

static size_t answer(uint8_t *o, const uint8_t *q, size_t ql, int cname, int rcode)
{
	memcpy(o, q, ql);
	o[2] = 0x81, o[3] = (uint8_t)(0x80 | rcode);
	o[7] = (uint8_t)(cname ? 2 : 1);
	size_t n = ql;
	if (cname) {
		static const uint8_t c[] = { 0xc0, 12, 0, 5, 0, 1, 0, 0, 0, 60, 0, 6, 3, 'c', 'd', 'n', 0xc0, 12 };
		memcpy(o + n, c, sizeof(c));
		n += sizeof(c);
	}
	static const uint8_t a[] = { 0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 93, 184, 215, 14 };
	memcpy(o + n, a, sizeof(a));
	return n + sizeof(a);
}

int main(void)
{
	uint8_t q[DNS_MAX], r[DNS_MAX];
	uint32_t a = 0, want;
	memcpy(&want, (uint8_t[]){ 93, 184, 215, 14 }, 4);

	size_t ql = dns_query(q, sizeof(q), 0x1234, "dl.example.org");
	CHECK(ql == 12 + 16 + 4 && q[12] == 2 && !memcmp(q + 13, "dl", 2) && q[15] == 7 && q[27] == 0);
	CHECK(dns_query(q, sizeof(q), 1, "a..b") == 0 && dns_query(q, sizeof(q), 1, "") == 0);
	CHECK(dns_query(q, 20, 1, "dl.example.org") == 0);
	ql = dns_query(q, sizeof(q), 0x1234, "dl.example.org.");
	CHECK(ql == 12 + 16 + 4);

	size_t rl = answer(r, q, ql, 0, 0);
	CHECK(dns_answer(r, rl, 0x1234, &a) == 0 && a == want);
	a = 0;
	rl = answer(r, q, ql, 1, 0);
	CHECK(dns_answer(r, rl, 0x1234, &a) == 0 && a == want);        /* through a CNAME */
	CHECK(dns_answer(r, rl, 0x1235, &a) == -1);                     /* another query's */
	CHECK(dns_answer(r, rl - 3, 0x1234, &a) == -1);                 /* cut short */
	rl = answer(r, q, ql, 0, 3);
	CHECK(dns_answer(r, rl, 0x1234, &a) == -1);                     /* NXDOMAIN */
	CHECK(dns_answer(q, ql, 0x1234, &a) == -1);                     /* a query, not an answer */

	CHECK(dns_is_ipv4("192.168.1.10", &a) && !memcmp(&a, (uint8_t[]){ 192, 168, 1, 10 }, 4));
	CHECK(!dns_is_ipv4("192.168.1", &a) && !dns_is_ipv4("256.1.1.1", &a) && !dns_is_ipv4("1.2.3.4.5", &a));
	CHECK(!dns_is_ipv4("example.org", &a) && !dns_is_ipv4("1.2.3.4x", &a) && !dns_is_ipv4("0001.2.3.4", &a));
	return CHECK_DONE("test_dns");
}
