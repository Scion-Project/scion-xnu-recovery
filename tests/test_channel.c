/* SPDX-License-Identifier: MIT-0 */
/*
 * The HTTP client and the channel install against an in-memory channel server (Content-Length, chunked and range
 * replies, and the ways a server or a channel can be wrong), writing into a fake BOOT and USERDATA.
 */
#include "../net/channel.h"
#include "../net/channel_flash.h"
#include "fakedev.h"
#include "../common/crypto.h"
#include "check.h"

#include <stdlib.h>

#define CHUNK 4096u
#define NCHUNK 6u

/* ---- the server ---- */
struct file { const char *name; uint8_t *data; size_t len; };
struct server {
	struct file files[4];
	int chunked_names;              /* send MANIFEST and root.chunks chunked */
	int ignore_range;               /* answer a range request with the whole file and 200 */
	int cut_short;                  /* close the connection half way through a body */
	int dials, fail_dial;
	char last_host[128];
};
struct conn {
	struct server *srv;
	char req[2048];
	size_t rl;
	uint8_t *out;
	size_t ol, at;
};

static void respond(struct conn *c)
{
	char path[512] = "", *p;
	unsigned long long a = 0, b = 0;
	int range = 0;
	struct file *f = NULL;

	sscanf(c->req, "GET %511s", path);
	if ((p = strstr(c->req, "\r\nRange: bytes=")) != NULL) {
		range = sscanf(p, "\r\nRange: bytes=%llu-%llu", &a, &b) == 2;
	}
	const char *name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
	for (int i = 0; i < 4; i++) {
		if (c->srv->files[i].name && strcmp(c->srv->files[i].name, name) == 0) {
			f = &c->srv->files[i];
		}
	}
	c->out = malloc(1 << 20);
	if (!f) {
		c->ol = (size_t)sprintf((char *)c->out, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n");
		return;
	}
	const uint8_t *body = f->data;
	size_t len = f->len;
	if (range && !c->srv->ignore_range) {
		if (b >= f->len || a > b) {
			c->ol = (size_t)sprintf((char *)c->out, "HTTP/1.1 416 Range Not Satisfiable\r\n\r\n");
			return;
		}
		body = f->data + a;
		len = (size_t)(b - a + 1);
		c->ol = (size_t)sprintf((char *)c->out, "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes %llu-%llu/%zu\r\n"
		    "Content-Length: %zu\r\n\r\n", a, b, f->len, len);
	} else if (c->srv->chunked_names && (strcmp(name, "MANIFEST") == 0 || strcmp(name, "root.chunks") == 0)) {
		c->ol = (size_t)sprintf((char *)c->out, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n");
		for (size_t off = 0; off < len; off += 7) {
			size_t n = len - off < 7 ? len - off : 7;
			c->ol += (size_t)sprintf((char *)c->out + c->ol, "%zx;ext=1\r\n", n);
			memcpy(c->out + c->ol, body + off, n);
			c->ol += n;
			memcpy(c->out + c->ol, "\r\n", 2);
			c->ol += 2;
		}
		c->ol += (size_t)sprintf((char *)c->out + c->ol, "0\r\nX-Trailer: 1\r\n\r\n");
		return;
	} else {
		c->ol = (size_t)sprintf((char *)c->out, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n\r\n", len);
	}
	memcpy(c->out + c->ol, body, len);
	c->ol += c->srv->cut_short ? len / 2 : len;
}

static long c_write(void *ctx, const void *buf, size_t n)
{
	struct conn *c = ctx;
	if (c->rl + n >= sizeof(c->req)) {
		return -1;
	}
	memcpy(c->req + c->rl, buf, n);
	c->rl += n;
	c->req[c->rl] = 0;
	if (!c->out && strstr(c->req, "\r\n\r\n")) {
		respond(c);
	}
	return (long)n;
}

static long c_read(void *ctx, void *buf, size_t n)
{
	struct conn *c = ctx;
	size_t take = c->ol - c->at;
	if (take > n) {
		take = n;
	}
	if (take > 1000) {
		take = 1000;            /* short reads, like a socket */
	}
	memcpy(buf, c->out + c->at, take);
	c->at += take;
	return (long)take;
}

static void c_close(void *ctx)
{
	struct conn *c = ctx;
	free(c->out);
	free(c);
}

static int dial(void *ctx, const char *host, uint16_t port, struct net_stream *s)
{
	struct server *srv = ctx;
	(void)port;
	srv->dials++;
	if (srv->fail_dial) {
		return -1;
	}
	snprintf(srv->last_host, sizeof(srv->last_host), "%s", host);
	struct conn *c = calloc(1, sizeof(*c));
	c->srv = srv;
	s->ctx = c;
	s->read = c_read;
	s->write = c_write;
	s->close = c_close;
	return 0;
}

/* ---- the phone ---- */
struct phone {
	uint8_t userdata[(NCHUNK + 20) * CHUNK];
	uint8_t boot[16384];
	int writes, boot_writes;
	int lose_chunk;                 /* a writer that says 0 but does not write this chunk (-1: none) */
};

static int ud_hash(void *ctx, uint64_t off, uint64_t len, uint8_t out[32])
{
	struct phone *ph = ctx;
	sha256(ph->userdata + off, (size_t)len, out);
	return 0;
}

static int ud_write(void *ctx, uint64_t off, const uint8_t *buf, size_t len, const uint8_t sha[32])
{
	struct phone *ph = ctx;
	uint8_t h[32];
	sha256(buf, len, h);
	if (memcmp(h, sha, 32) != 0) {
		return -1;
	}
	ph->writes++;
	if ((int)(off / CHUNK) != ph->lose_chunk) {
		memcpy(ph->userdata + off, buf, len);
	}
	return 0;
}

static int bt_hash(void *ctx, uint64_t len, uint8_t out[32])
{
	struct phone *ph = ctx;
	sha256(ph->boot, (size_t)len, out);
	return 0;
}

static int bt_write(void *ctx, const uint8_t *img, size_t len, const uint8_t sha[32])
{
	struct phone *ph = ctx;
	(void)sha;
	memcpy(ph->boot, img, len);
	ph->boot_writes++;
	return 0;
}

/* ---- the channel ---- */
static uint8_t boot_img[10000], root_img[NCHUNK * CHUNK];
static char manifest[1024], chunks_txt[1024];
static struct server srv;
static struct phone ph;
static struct channel_target tgt;
static uint8_t bbuf[16384], cbuf[CHUNK > 2048 ? CHUNK : 2048], hashes[64][32];
static struct channel_bufs bufs = { bbuf, sizeof(bbuf), cbuf, sizeof(cbuf), hashes, 64 };

static void chunks_text(const uint8_t *img, char *out, uint8_t ident[32])
{
	size_t n = 0;
	out[n++] = '[';
	for (unsigned i = 0; i < NCHUNK; i++) {
		uint8_t h[32];
		sha256(img + i * CHUNK, CHUNK, h);
		if (i) {
			out[n++] = ',';
			out[n++] = ' ';
		}
		out[n++] = '"';
		hex_encode(h, 32, out + n);
		n += 64;
		out[n++] = '"';
	}
	out[n++] = ']';
	out[n] = 0;
	sha256(out, n, ident);
}

static void make_channel(int root)
{
	uint8_t bs[32], ident[32];
	char bh[65], ih[65];
	for (size_t i = 0; i < sizeof(boot_img); i++) {
		boot_img[i] = (uint8_t)(i * 7 + 3);
	}
	for (size_t i = 0; i < sizeof(root_img); i++) {
		root_img[i] = (uint8_t)(i / CHUNK * 31 + i);
	}
	sha256(boot_img, sizeof(boot_img), bs);
	hex_encode(bs, 32, bh);
	chunks_text(root_img, chunks_txt, ident);
	hex_encode(ident, 32, ih);
	snprintf(manifest, sizeof(manifest), "name=T99-test\nboot_sha256=%s\nroot_chunks_sha256=%s\n"
	    "sk_commit=0123abc\nboot_cmdline=sweetdef=0 rd=md0\nnote=a test channel\n", bh, root ? ih : "none (BOOT only)");
	memset(&srv, 0, sizeof(srv));
	srv.files[0] = (struct file){ "MANIFEST", (uint8_t *)manifest, strlen(manifest) };
	srv.files[1] = (struct file){ "boot.img", boot_img, sizeof(boot_img) };
	srv.files[2] = (struct file){ "root.chunks", (uint8_t *)chunks_txt, strlen(chunks_txt) };
	srv.files[3] = (struct file){ "root.img", root_img, sizeof(root_img) };
	memset(&ph, 0, sizeof(ph));
	ph.lose_chunk = -1;
	tgt = (struct channel_target){ &ph, CONSOLE_TAIL_BYTES + sizeof(ph.userdata), CHUNK, ud_hash, ud_write, bt_hash, bt_write };
}

static struct net_dialer dialer = { &srv, dial };
static struct manifest m;
static char why[160];
static int progress_calls, saw_done;
static void prog(void *ctx, const struct channel_progress *p)
{
	(void)ctx;
	progress_calls++;
	saw_done |= p->phase == CH_DONE;
}

static int install(void)
{
	return channel_install(&dialer, "http://channel.local:8080/s9/current/", &tgt, &bufs, prog, NULL, &m, why);
}

/* the phone holds exactly the channel: every root chunk and BOOT */
static int phone_is_channel(void)
{
	return memcmp(ph.userdata, root_img, sizeof(root_img)) == 0 && memcmp(ph.boot, boot_img, sizeof(boot_img)) == 0;
}

static int phone_untouched(void)
{
	static const uint8_t zero[sizeof(ph.userdata)];
	return ph.writes == 0 && ph.boot_writes == 0 && memcmp(ph.userdata, zero, sizeof(zero)) == 0;
}

int main(void)
{
	const char *w;
	struct url u, j;

	/* URLs */
	CHECK(url_parse("http://10.0.0.2:8000/ch/T1/", &u, &w) == 0 && strcmp(u.host, "10.0.0.2") == 0 && u.port == 8000 &&
	    strcmp(u.path, "/ch/T1/") == 0);
	CHECK(url_join(&u, "MANIFEST", &j) == 0 && strcmp(j.path, "/ch/T1/MANIFEST") == 0);
	CHECK(url_parse("HTTP://host", &u, &w) == 0 && u.port == 80 && strcmp(u.path, "/") == 0);
	CHECK(url_parse("https://host/", &u, &w) != 0);
	CHECK(url_parse("http://:80/", &u, &w) != 0);
	CHECK(url_parse("http://host:0/", &u, &w) != 0);
	CHECK(url_parse("http://host:65536/", &u, &w) != 0);
	CHECK(url_parse("http://host:/", &u, &w) != 0);
	CHECK(url_parse("http://ho st/", &u, &w) != 0);
	CHECK(url_parse("http://host/a b", &u, &w) != 0);
	CHECK(url_parse("http://host/a\r\nX: y", &u, &w) != 0);

	/* a whole install; MANIFEST and root.chunks sent chunked, with extensions and a trailer */
	make_channel(1);
	srv.chunked_names = 1;
	CHECK(install() == 0);
	CHECK(phone_is_channel() && ph.writes == (int)NCHUNK && ph.boot_writes == 1);
	CHECK(strcmp(m.name, "T99-test") == 0 && m.has_root && saw_done && progress_calls > 10);
	CHECK(strcmp(srv.last_host, "channel.local") == 0);
	/* again: nothing differs, nothing is written */
	ph.writes = ph.boot_writes = 0;
	CHECK(install() == 0 && ph.writes == 0 && ph.boot_writes == 0);
	/* one chunk differs on the phone: only it is written */
	ph.userdata[3 * CHUNK + 5] ^= 1;
	CHECK(install() == 0 && ph.writes == 1 && ph.boot_writes == 0 && phone_is_channel());
	/* a BOOT-only channel: USERDATA is not touched */
	make_channel(0);
	CHECK(install() == 0 && ph.writes == 0 && ph.boot_writes == 1 && !m.has_root);

	/* (check 42) boot.img is not the MANIFEST's: nothing at all is written */
	make_channel(1);
	boot_img[100] ^= 1;
	CHECK(install() != 0 && phone_untouched());
	/* (check 40) root.img and root.chunks both replaced, the MANIFEST not: refused before any write */
	make_channel(1);
	{
		uint8_t ident[32];
		root_img[2 * CHUNK] ^= 0x55;
		chunks_text(root_img, chunks_txt, ident);
		srv.files[2].len = strlen(chunks_txt);
	}
	CHECK(install() != 0 && phone_untouched());
	/* (check 41) one chunk of root.img is not what root.chunks lists: the chunks before it are written, it is not,
	 * and BOOT is not */
	make_channel(1);
	root_img[4 * CHUNK + 9] ^= 0x80;
	CHECK(install() != 0 && ph.writes == 4 && ph.boot_writes == 0);
	CHECK(strstr(why, "chunk 4") != NULL);
	/* (check 43) a root that would reach USERDATA's console-log tail */
	make_channel(1);
	tgt.userdata_bytes = CONSOLE_TAIL_BYTES + (NCHUNK - 1) * CHUNK;
	CHECK(install() != 0 && phone_untouched());
	tgt.userdata_bytes = CONSOLE_TAIL_BYTES + NCHUNK * CHUNK;
	CHECK(install() == 0);
	/* (check 44) a writer that loses a chunk but says it wrote it: the VERIFY pass refuses, BOOT is not written */
	make_channel(1);
	ph.lose_chunk = 2;
	CHECK(install() != 0 && ph.boot_writes == 0 && strstr(why, "VERIFY") != NULL);

	/* the transport's failures: each refused, nothing written */
	make_channel(1);
	srv.ignore_range = 1;           /* a server without ranges */
	CHECK(install() != 0 && ph.writes == 0 && ph.boot_writes == 0);
	make_channel(1);
	srv.cut_short = 1;
	CHECK(install() != 0 && phone_untouched());
	make_channel(1);
	srv.files[0].name = "nothing";  /* no MANIFEST: 404 */
	CHECK(install() != 0 && strstr(why, "404") != NULL);
	make_channel(1);
	srv.fail_dial = 1;
	CHECK(install() != 0 && phone_untouched());
	make_channel(1);
	strcpy(manifest, "name=x\nboot_sha256=zz\n");
	srv.files[0].len = strlen(manifest);
	CHECK(install() != 0 && strstr(why, "MANIFEST refused") != NULL && phone_untouched());
	CHECK(channel_install(&dialer, "ftp://x/", &tgt, &bufs, NULL, NULL, &m, why) != 0);

	/* the same install through flash/ on the pretend S9: BOOT and USERDATA written and read back, nothing else */
	{
		static struct fakedev fd;
		struct channel_flash cf;
		struct channel_target ft;
		static char before[4096], after[4096];
		fakedev_s9(&fd, (8ull << 30) / 4096);
		CHECK(flash_protected_hashes(&fakedev_ops, &fd, before, sizeof(before)) == FLASH_OK);
		make_channel(1);
		CHECK(channel_flash_target(&cf, &fakedev_ops, &fd, CHUNK, &ft) == 0 && ft.userdata_bytes == 8ull << 30);
		CHECK(channel_install(&dialer, "http://channel.local:8080/s9/current/", &ft, &bufs, NULL, NULL, &m, why) == 0);
		channel_flash_close(&cf);
		CHECK(memcmp(fakedev_find(&fd, "USERDATA")->data, root_img, sizeof(root_img)) == 0);
		CHECK(memcmp(fakedev_find(&fd, "BOOT")->data, boot_img, sizeof(boot_img)) == 0);
		CHECK(flash_protected_hashes(&fakedev_ops, &fd, after, sizeof(after)) == FLASH_OK && strcmp(before, after) == 0);
		/* a write that lands wrong: the read-back stops the install, and the reason says so */
		make_channel(1);
		fakedev_find(&fd, "USERDATA")->data[2 * CHUNK] ^= 1;    /* chunk 2 must be written again */
		fd.corrupt_writes = 1;
		CHECK(channel_flash_target(&cf, &fakedev_ops, &fd, CHUNK, &ft) == 0);
		CHECK(channel_install(&dialer, "http://channel.local:8080/s9/current/", &ft, &bufs, NULL, NULL, &m, why) != 0);
		CHECK(strstr(cf.why, "read-back differs") != NULL);
		channel_flash_close(&cf);
		fakedev_free(&fd);
	}
	return CHECK_DONE("channel");
}
