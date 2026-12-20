/* SPDX-License-Identifier: MIT-0 */
/*
 * A small HTTP/1.1 client: GET (optionally a byte range) over any byte stream, Content-Length and chunked bodies.
 * No redirects, no TLS, no keep-alive: integrity comes from the MANIFEST's hashes, not from the transport, and every
 * byte is hashed before it is written (net/channel.c). Portable C, no I/O of its own.
 */
#ifndef SXR_HTTP_H
#define SXR_HTTP_H
#include <stddef.h>
#include <stdint.h>

struct net_stream {
	void *ctx;
	long (*read)(void *ctx, void *buf, size_t n);           /* >0 bytes, 0 at EOF, <0 an error */
	long (*write)(void *ctx, const void *buf, size_t n);
	void (*close)(void *ctx);
};
/* opens a TCP connection; the target's is sockets on en0, the tests' an in-memory server */
struct net_dialer {
	void *ctx;
	int (*dial)(void *ctx, const char *host, uint16_t port, struct net_stream *out);
};

struct url {
	char host[128];
	uint16_t port;
	char path[512];
};
int url_parse(const char *s, struct url *u, const char **why);         /* http://host[:port]/path only */
int url_join(const struct url *base, const char *name, struct url *out); /* base's directory + name */

struct http_body {
	struct net_stream s;
	int status;
	int chunked;
	int64_t length;         /* Content-Length, -1 when chunked or absent */
	int64_t left;           /* of the current chunk or the whole body */
	int eof;
	uint8_t buf[2048];
	size_t have, at;
};

/* GET u (range_len 0: the whole resource, else bytes [range_off, range_off + range_len)). 0 and an open body with
 * status 200 or 206; else -1 with *why (the connection is closed). */
int http_get(const struct net_dialer *d, const struct url *u, uint64_t range_off, uint64_t range_len,
    struct http_body *b, const char **why);
/* up to n bytes of the body: >0, 0 at its end, <0 on an error or a malformed body */
long http_read(struct http_body *b, void *buf, size_t n);
/* exactly n bytes, or -1 */
int http_read_full(struct http_body *b, void *buf, size_t n);
void http_close(struct http_body *b);
#endif
