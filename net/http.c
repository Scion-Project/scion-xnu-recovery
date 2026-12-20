/* SPDX-License-Identifier: MIT-0 */
#include "http.h"

#include <stdio.h>
#include <string.h>

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int prefix_ci(const char *s, const char *p)
{
	for (; *p; s++, p++) {
		if (lower((unsigned char)*s) != lower((unsigned char)*p)) {
			return 0;
		}
	}
	return 1;
}

int url_parse(const char *s, struct url *u, const char **why)
{
	const char *h, *e, *slash;
	size_t hl;

	memset(u, 0, sizeof(*u));
	if (!prefix_ci(s, "http://")) {
		*why = "only http:// URLs (the images are checked by their hashes, not by the transport)";
		return -1;
	}
	h = s + 7;
	slash = strchr(h, '/');
	e = slash ? slash : h + strlen(h);
	const char *colon = memchr(h, ':', (size_t)(e - h));
	hl = (size_t)((colon ? colon : e) - h);
	if (hl == 0 || hl >= sizeof(u->host)) {
		*why = "the URL has no host, or a host too long";
		return -1;
	}
	for (size_t i = 0; i < hl; i++) {
		char c = h[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) {
			*why = "the URL's host has a character a host name cannot have";
			return -1;
		}
	}
	memcpy(u->host, h, hl);
	u->port = 80;
	if (colon) {
		unsigned long p = 0;
		const char *c = colon + 1;
		if (c == e) {
			*why = "the URL's port is empty";
			return -1;
		}
		for (; c < e; c++) {
			if (*c < '0' || *c > '9' || (p = p * 10 + (unsigned long)(*c - '0')) > 65535) {
				*why = "the URL's port is not a number from 1 to 65535";
				return -1;
			}
		}
		if (p == 0) {
			*why = "the URL's port is not a number from 1 to 65535";
			return -1;
		}
		u->port = (uint16_t)p;
	}
	const char *path = slash ? slash : "/";
	if (strlen(path) >= sizeof(u->path)) {
		*why = "the URL's path is too long";
		return -1;
	}
	for (const char *c = path; *c; c++) {
		if ((unsigned char)*c <= ' ' || *c == 0x7f) {
			*why = "the URL's path has a space or a control character";
			return -1;
		}
	}
	strcpy(u->path, path);
	return 0;
}

int url_join(const struct url *base, const char *name, struct url *out)
{
	const char *last = strrchr(base->path, '/');
	size_t dl = last ? (size_t)(last - base->path) + 1 : 0;
	if (dl + strlen(name) >= sizeof(out->path)) {
		return -1;
	}
	*out = *base;
	memcpy(out->path, base->path, dl);
	strcpy(out->path + dl, name);
	return 0;
}

static int fill(struct http_body *b)
{
	if (b->at == b->have) {
		b->at = b->have = 0;
	}
	if (b->have == sizeof(b->buf)) {
		return -1;
	}
	long n = b->s.read(b->s.ctx, b->buf + b->have, sizeof(b->buf) - b->have);
	if (n <= 0) {
		return n < 0 ? -1 : 0;
	}
	b->have += (size_t)n;
	return 1;
}

/* one line (CRLF, or LF) into line; 0, or -1 on EOF/too long */
static int get_line(struct http_body *b, char *line, size_t cap)
{
	size_t n = 0;
	for (;;) {
		while (b->at < b->have) {
			char c = (char)b->buf[b->at++];
			if (c == '\n') {
				if (n && line[n - 1] == '\r') {
					n--;
				}
				line[n] = 0;
				return 0;
			}
			if (n + 1 >= cap) {
				return -1;
			}
			line[n++] = c;
		}
		if (fill(b) <= 0) {
			return -1;
		}
	}
}

static int parse_u64(const char *s, int base, uint64_t *out)
{
	uint64_t v = 0;
	int any = 0;
	for (; *s; s++) {
		int d = *s >= '0' && *s <= '9' ? *s - '0' : base == 16 && lower(*s) >= 'a' && lower(*s) <= 'f' ? lower(*s) - 'a' + 10 : -1;
		if (d < 0) {
			break;
		}
		if (v > (UINT64_MAX - (uint64_t)d) / (uint64_t)base) {
			return -1;
		}
		v = v * (uint64_t)base + (uint64_t)d;
		any = 1;
	}
	while (*s == ' ' || *s == '\t') {
		s++;
	}
	if (!any || (*s && !(base == 16 && *s == ';'))) {      /* chunk extensions (";...") are ignored */
		return -1;
	}
	*out = v;
	return 0;
}

static int fail(struct http_body *b, const char **why, const char *w)
{
	*why = w;
	http_close(b);
	return -1;
}

int http_get(const struct net_dialer *d, const struct url *u, uint64_t off, uint64_t len, struct http_body *b,
    const char **why)
{
	char req[1024], line[1024];
	int n;

	memset(b, 0, sizeof(*b));
	b->length = -1;
	if (d->dial(d->ctx, u->host, u->port, &b->s) != 0) {
		*why = "could not connect to the channel server";
		return -1;
	}
	if (len) {
		n = snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s\r\nRange: bytes=%llu-%llu\r\n"
		    "User-Agent: scion-xnu-recovery\r\nConnection: close\r\n\r\n", u->path, u->host,
		    (unsigned long long)off, (unsigned long long)(off + len - 1));
	} else {
		n = snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: scion-xnu-recovery\r\n"
		    "Connection: close\r\n\r\n", u->path, u->host);
	}
	if (n <= 0 || (size_t)n >= sizeof(req)) {
		return fail(b, why, "the request is too long");
	}
	for (int sent = 0; sent < n;) {
		long w = b->s.write(b->s.ctx, req + sent, (size_t)(n - sent));
		if (w <= 0) {
			return fail(b, why, "the connection closed while sending the request");
		}
		sent += (int)w;
	}
	if (get_line(b, line, sizeof(line)) != 0 || (!prefix_ci(line, "HTTP/1.1 ") && !prefix_ci(line, "HTTP/1.0 ")) ||
	    line[9] < '1' || line[9] > '5' || line[10] < '0' || line[10] > '9' || line[11] < '0' || line[11] > '9' ||
	    (line[12] != ' ' && line[12] != 0)) {
		return fail(b, why, "the server's reply is not HTTP");
	}
	b->status = (line[9] - '0') * 100 + (line[10] - '0') * 10 + (line[11] - '0');
	int range_ok = 0;
	for (;;) {
		if (get_line(b, line, sizeof(line)) != 0) {
			return fail(b, why, "the server's reply headers are cut short or too long");
		}
		if (!line[0]) {
			break;
		}
		const char *v = strchr(line, ':');
		if (!v) {
			return fail(b, why, "a reply header has no ':'");
		}
		v++;
		while (*v == ' ' || *v == '\t') {
			v++;
		}
		if (prefix_ci(line, "content-length:")) {
			uint64_t cl;
			if (parse_u64(v, 10, &cl) != 0 || cl > INT64_MAX || (b->length >= 0 && (uint64_t)b->length != cl)) {
				return fail(b, why, "the reply's Content-Length is malformed (or given twice, differently)");
			}
			b->length = (int64_t)cl;
		} else if (prefix_ci(line, "transfer-encoding:")) {
			if (!prefix_ci(v, "chunked") || v[7]) {
				return fail(b, why, "the reply's Transfer-Encoding is not chunked");
			}
			b->chunked = 1;
		} else if (prefix_ci(line, "content-range:")) {
			char want[96];
			snprintf(want, sizeof(want), "bytes %llu-%llu/", (unsigned long long)off,
			    (unsigned long long)(off + len - 1));
			range_ok = len && prefix_ci(v, want);
		}
	}
	if (b->status != 200 && b->status != 206) {
		return fail(b, why, b->status == 404 ? "the channel server has no such file (404)" :
		    "the channel server refused the request (not 200 or 206)");
	}
	if (len && (b->status != 206 || !range_ok)) {
		return fail(b, why, "the server did not send the byte range asked for (no 206 with that Content-Range)");
	}
	if (b->chunked) {
		b->length = -1;
		b->left = 0;
	} else if (b->length >= 0) {
		b->left = b->length;
	} else {
		b->left = -1;           /* to EOF */
	}
	if (len && b->length >= 0 && (uint64_t)b->length != len) {
		return fail(b, why, "the server's range reply has another length");
	}
	return 0;
}

long http_read(struct http_body *b, void *buf, size_t n)
{
	char line[128];

	if (b->eof || n == 0) {
		return 0;
	}
	if (b->chunked && b->left == 0) {
		uint64_t size;
		if (get_line(b, line, sizeof(line)) != 0 || parse_u64(line, 16, &size) != 0 || size > INT64_MAX) {
			return -1;
		}
		if (size == 0) {
			while (get_line(b, line, sizeof(line)) == 0 && line[0]) {
				;               /* trailers */
			}
			b->eof = 1;
			return 0;
		}
		b->left = (int64_t)size;
	}
	if (b->left == 0) {
		b->eof = 1;
		return 0;
	}
	if (b->at == b->have) {
		int f = fill(b);
		if (f <= 0) {
			if (f == 0 && b->left < 0) {
				b->eof = 1;
				return 0;
			}
			return -1;      /* cut short */
		}
	}
	size_t take = b->have - b->at;
	if (take > n) {
		take = n;
	}
	if (b->left > 0 && (uint64_t)take > (uint64_t)b->left) {
		take = (size_t)b->left;
	}
	memcpy(buf, b->buf + b->at, take);
	b->at += take;
	if (b->left > 0) {
		b->left -= (int64_t)take;
		if (b->chunked && b->left == 0 && (get_line(b, line, sizeof(line)) != 0 || line[0])) {
			return -1;      /* the CRLF after a chunk */
		}
	}
	return (long)take;
}

int http_read_full(struct http_body *b, void *buf, size_t n)
{
	uint8_t *p = buf;
	while (n) {
		long r = http_read(b, p, n);
		if (r <= 0) {
			return -1;
		}
		p += r;
		n -= (size_t)r;
	}
	return 0;
}

void http_close(struct http_body *b)
{
	if (b->s.close) {
		b->s.close(b->s.ctx);
		b->s.close = NULL;
	}
}
