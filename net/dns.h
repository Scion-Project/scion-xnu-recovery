/* SPDX-License-Identifier: MIT-0 */
/* An A-record lookup (RFC 1035): the query, and the first IPv4 address in the answer. No recursion of our own. */
#ifndef SXR_DNS_H
#define SXR_DNS_H
#include <stddef.h>
#include <stdint.h>
#define DNS_MAX 512
size_t dns_query(uint8_t *out, size_t cap, uint16_t id, const char *host);     /* 0: the name will not go in */
int dns_answer(const uint8_t *p, size_t len, uint16_t id, uint32_t *addr);   /* 0 and the address (network order), or -1 */
int dns_is_ipv4(const char *s, uint32_t *addr);                                 /* a dotted quad: 1 */
#endif
