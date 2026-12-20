/* SPDX-License-Identifier: MIT-0 */
#include "server.h"
#include "../common/crypto.h"
#include "../common/manifest.h"
#include "../common/mutate.h"

#include <stdio.h>
#include <string.h>

#define CONSOLE_TAIL (64ull << 20)

static int reply(struct usb_server *s, const struct usb_frame_in *f, uint8_t flags, const void *p, uint32_t n)
{
	size_t len = usb_frame(s->out, f->type, (uint8_t)(USB_F_REPLY | flags), f->seq, p, n);
	for (size_t at = 0; at < len;) {
		long w = s->env.write(s->env.ctx, s->out + at, len - at);
		if (w <= 0) {
			return -1;
		}
		at += (size_t)w;
	}
	return 0;
}

static int ok(struct usb_server *s, const struct usb_frame_in *f)
{
	return reply(s, f, 0, NULL, 0);
}

static int err(struct usb_server *s, const struct usb_frame_in *f, const char *why)
{
	s->errors++;
	return reply(s, f, USB_F_ERROR, why, (uint32_t)strlen(why));
}

/* USERDATA's table entry (for its size and for hashing); 0 or -1 */
static int userdata(struct usb_server *s, struct part *out)
{
	static struct part t[FLASH_TABLE_MAX];
	unsigned n = 0;
	if (s->env.ops->table(s->env.ops_ctx, t, FLASH_TABLE_MAX, &n) != 0 || n > FLASH_TABLE_MAX) {
		return -1;
	}
	for (unsigned i = 0; i < n; i++) {
		if (strcmp(t[i].name, "USERDATA") == 0) {
			*out = t[i];
			return 0;
		}
	}
	return -1;
}

static int find(struct usb_server *s, const char *name, struct part *out)
{
	static struct part t[FLASH_TABLE_MAX];
	unsigned n = 0;
	if (s->env.ops->table(s->env.ops_ctx, t, FLASH_TABLE_MAX, &n) != 0 || n > FLASH_TABLE_MAX) {
		return -1;
	}
	for (unsigned i = 0; i < n; i++) {
		if (strcmp(t[i].name, name) == 0) {
			*out = t[i];
			return 0;
		}
	}
	return -1;
}

static int hello(struct usb_server *s, const struct usb_frame_in *f)
{
	char t[512];
	struct part ud = { 0 }, bt = { 0 };
	find(s, "USERDATA", &ud);
	find(s, "BOOT", &bt);
	int n = snprintf(t, sizeof(t), "protocol=sxr-usb 1\nrecovery=%s\ndevice=%s\nuserdata_bytes=%llu\nboot_bytes=%llu\n"
	    "chunk_bytes=%llu\nmax_payload=%u\npiece_bytes=%zu\n", s->env.version, s->env.device,
	    (unsigned long long)(ud.blocks * ud.block_size), (unsigned long long)(bt.blocks * bt.block_size),
	    (unsigned long long)s->env.chunk_bytes, USB_MAX_PAYLOAD, s->env.piece_cap);
	return reply(s, f, 0, t, (uint32_t)n);
}

static int chunk_hashes(struct usb_server *s, const struct usb_frame_in *f)
{
	static uint8_t h[USB_MAX_PAYLOAD];
	struct part ud;
	if (f->len != 8) {
		return err(s, f, "CHUNK_HASHES takes {first, count}");
	}
	uint32_t first = get_le32(f->payload), count = get_le32(f->payload + 4);
	if (userdata(s, &ud) != 0) {
		return err(s, f, "no USERDATA in the partition table");
	}
	uint64_t size = ud.blocks * ud.block_size;
	if (count == 0 || count > USB_MAX_PAYLOAD / 32 || ((uint64_t)first + count) * s->env.chunk_bytes > size) {
		return err(s, f, "those chunks are not all in USERDATA");
	}
	for (uint32_t i = 0; i < count; i++) {
		if (flash_hash_range(s->env.ops, s->env.ops_ctx, &ud, (uint64_t)(first + i) * s->env.chunk_bytes,
		    s->env.chunk_bytes, h + 32 * i) != FLASH_OK) {
			return err(s, f, "USERDATA could not be read");
		}
		if (s->env.progress) {
			s->env.progress(s->env.ctx, "hashing USERDATA", i + 1, count);
		}
	}
	return reply(s, f, 0, h, count * 32);
}

static int begin(struct usb_server *s, const struct usb_frame_in *f)
{
	struct part ud;
	if (f->len != 1 + 4 + 8 + 32) {
		return err(s, f, "BEGIN takes {target, index, len, sha256}");
	}
	int target = f->payload[0];
	uint32_t index = get_le32(f->payload + 1);
	uint64_t len = get_le64(f->payload + 5);
	s->target = -1;
	if (target != USB_T_BOOT && target != USB_T_USERDATA) {
		return err(s, f, "a write's target is BOOT (0) or USERDATA (1): nothing else is written");
	}
	if (len == 0 || len > s->env.piece_cap) {
		return err(s, f, "the piece is empty or larger than the recovery's buffer");
	}
	if (target == USB_T_USERDATA) {
		if (len != s->env.chunk_bytes) {
			return err(s, f, "a USERDATA piece is exactly one chunk");
		}
		if (userdata(s, &ud) != 0) {
			return err(s, f, "no USERDATA in the partition table");
		}
		uint64_t size = ud.blocks * ud.block_size;
		/* the root never reaches USERDATA's last 64 MiB: the kernel's console log lives there */
		if (SXR_CHECK(65) && (size < CONSOLE_TAIL || ((uint64_t)index + 1) * s->env.chunk_bytes > size - CONSOLE_TAIL)) {
			return err(s, f, "that chunk would reach USERDATA's last 64 MiB (the console log): refused");
		}
	}
	s->target = target;
	s->index = index;
	s->len = len;
	s->got = 0;
	memcpy(s->sha, f->payload + 13, 32);
	return ok(s, f);
}

static int data(struct usb_server *s, const struct usb_frame_in *f)
{
	if (s->target < 0 || f->len < 8) {
		return err(s, f, "DATA without a BEGIN");
	}
	uint64_t off = get_le64(f->payload);
	uint32_t n = f->len - 8;
	if (SXR_CHECK(61) && off != s->got) {
		s->target = -1;
		return err(s, f, "DATA out of order (a gap or an overlap): the piece is dropped, BEGIN again");
	}
	if (SXR_CHECK(62) && (n > s->len || off + n > s->len)) {
		s->target = -1;
		return err(s, f, "DATA past the piece's length: the piece is dropped");
	}
	if (off + n > s->env.piece_cap) {
		s->target = -1;
		return err(s, f, "DATA past the recovery's buffer");
	}
	memcpy(s->env.piece + off, f->payload + 8, n);
	s->got = off + n;
	if (s->env.progress) {
		s->env.progress(s->env.ctx, s->target == USB_T_BOOT ? "receiving boot.img" : "receiving a root chunk", s->got,
		    s->len);
	}
	return ok(s, f);
}

static int end(struct usb_server *s, const struct usb_frame_in *f)
{
	uint8_t h[32];
	struct flash fl;
	enum flash_err e;
	char why[200];
	int target = s->target;

	s->target = -1;
	if (target < 0) {
		return err(s, f, "END without a BEGIN");
	}
	if (SXR_CHECK(63) && s->got != s->len) {
		return err(s, f, "END before all the piece's bytes came: nothing written");
	}
	sha256(s->env.piece, (size_t)s->len, h);
	if (SXR_CHECK(60) && !ct_equal(h, s->sha, 32)) {
		return err(s, f, "the piece is not the sha256 BEGIN gave (damaged on the way?): nothing written");
	}
	e = flash_open(&fl, s->env.ops, s->env.ops_ctx, target == USB_T_BOOT ? "BOOT" : "USERDATA");
	if (e == FLASH_OK) {
		e = target == USB_T_BOOT ? flash_write_image(&fl, s->env.piece, (size_t)s->len, s->sha) :
		    flash_write_at(&fl, (uint64_t)s->index * s->env.chunk_bytes, s->env.piece, (size_t)s->len, s->sha);
	}
	snprintf(why, sizeof(why), "%s: %s", flash_strerror(e), fl.why);
	flash_close(&fl);
	return e == FLASH_OK ? ok(s, f) : err(s, f, why);
}

static int boot_hash(struct usb_server *s, const struct usb_frame_in *f)
{
	struct part bt;
	uint8_t h[32];
	if (f->len != 8 || find(s, "BOOT", &bt) != 0) {
		return err(s, f, "BOOT_HASH takes {len}, and the table must have BOOT");
	}
	uint64_t len = get_le64(f->payload);
	if (len == 0 || len > bt.blocks * bt.block_size) {
		return err(s, f, "that length is not inside BOOT");
	}
	if (flash_hash_range(s->env.ops, s->env.ops_ctx, &bt, 0, len, h) != FLASH_OK) {
		return err(s, f, "BOOT could not be read");
	}
	return reply(s, f, 0, h, 32);
}

static int verify(struct usb_server *s, const struct usb_frame_in *f)
{
	static uint8_t hs[16384][32];
	struct part ud;
	struct chunk_list cl = { .sha256 = hs, .capacity = 16384 };
	uint8_t id[32];
	if (f->len != 36 || userdata(s, &ud) != 0) {
		return err(s, f, "VERIFY takes {count, identity}");
	}
	cl.count = get_le32(f->payload);
	if (cl.count == 0 || cl.count > cl.capacity || (uint64_t)cl.count * s->env.chunk_bytes > ud.blocks * ud.block_size) {
		return err(s, f, "that many chunks are not in USERDATA");
	}
	for (uint32_t i = 0; i < cl.count; i++) {
		if (flash_hash_range(s->env.ops, s->env.ops_ctx, &ud, (uint64_t)i * s->env.chunk_bytes, s->env.chunk_bytes,
		    hs[i]) != FLASH_OK) {
			return err(s, f, "USERDATA could not be read");
		}
		if (s->env.progress) {
			s->env.progress(s->env.ctx, "verifying USERDATA", i + 1, cl.count);
		}
	}
	chunks_identity(&cl, id);
	if (SXR_CHECK(64) && !ct_equal(id, f->payload + 4, 32)) {
		return err(s, f, "VERIFY: USERDATA is not the root image");
	}
	return reply(s, f, 0, id, 32);
}

static int read_ud(struct usb_server *s, const struct usb_frame_in *f)
{
	static uint8_t b[USB_MAX_PAYLOAD + 2 * 65536];
	struct part ud;
	void *h;
	if (f->len != 12 || userdata(s, &ud) != 0) {
		return err(s, f, "READ takes {offset, len}");
	}
	uint64_t off = get_le64(f->payload), size = ud.blocks * ud.block_size;
	uint32_t n = get_le32(f->payload + 8);
	if (n == 0 || n > USB_MAX_PAYLOAD || off > size || n > size - off) {
		return err(s, f, "that range is not inside USERDATA");
	}
	if (s->env.ops->open(s->env.ops_ctx, ud.dev, 0, &h) != 0) {
		return err(s, f, "USERDATA could not be opened");
	}
	/* the device moves whole blocks: read the blocks the range touches, answer with the range */
	uint64_t bs = ud.block_size, start = off - off % bs, end = (off + n + bs - 1) / bs * bs;
	int e = bs == 0 || bs > 65536 || end > size ? -1 : s->env.ops->pread(h, b, (size_t)(end - start), start);
	s->env.ops->close(h);
	return e ? err(s, f, "USERDATA could not be read") : reply(s, f, 0, b + (off - start), n);
}

static int handle(struct usb_server *s, const struct usb_frame_in *f)
{
	static char prot[8192];
	s->frames++;
	if (f->flags & USB_F_REPLY) {
		return 0;               /* our own replies echoed back: ignored */
	}
	switch (f->type) {
	case USB_HELLO:
		return hello(s, f);
	case USB_PROT:
		if (flash_protected_hashes(s->env.ops, s->env.ops_ctx, prot, sizeof(prot)) != FLASH_OK) {
			return err(s, f, "the protected partitions could not be read");
		}
		return reply(s, f, 0, prot, (uint32_t)strlen(prot));
	case USB_CHUNK_HASHES:
		return chunk_hashes(s, f);
	case USB_BEGIN:
		if (s->env.may_write && !s->env.may_write(s->env.ctx)) {
			return err(s, f, "writes are not allowed yet: confirm on the phone's USB page");
		}
		return begin(s, f);
	case USB_DATA:
		return data(s, f);
	case USB_END:
		return end(s, f);
	case USB_BOOT_HASH:
		return boot_hash(s, f);
	case USB_VERIFY:
		return verify(s, f);
	case USB_READ:
		return read_ud(s, f);
	case USB_REBOOT:
		if (f->len != 1 || f->payload[0] > 2) {
			return err(s, f, "REBOOT takes a target: 0 system, 1 recovery, 2 download");
		}
		if (ok(s, f) != 0) {
			return -1;
		}
		return s->env.reboot ? s->env.reboot(s->env.ctx, f->payload[0]) : 0;
	case USB_LOG: {
		const char *l = s->env.log ? s->env.log(s->env.ctx) : "";
		size_t n = strlen(l);
		if (n > USB_MAX_PAYLOAD) {
			l += n - USB_MAX_PAYLOAD;
			n = USB_MAX_PAYLOAD;
		}
		return reply(s, f, 0, l, (uint32_t)n);
	}
	default:
		return err(s, f, "unknown request");
	}
}

void usb_server_init(struct usb_server *s, const struct usb_env *env)
{
	memset(s, 0, sizeof(*s));
	s->env = *env;
	s->target = -1;
	usb_dec_init(&s->dec);
}

int usb_server_feed(struct usb_server *s, const uint8_t *p, size_t n)
{
	while (n) {
		struct usb_frame_in f;
		int got;
		size_t used = usb_dec_feed(&s->dec, p, n, &f, &got);
		p += used;
		n -= used;
		if (got && handle(s, &f) != 0) {
			return -1;
		}
		if (!got && used == 0) {
			break;
		}
	}
	/* a frame completed by the last bytes */
	for (;;) {
		struct usb_frame_in f;
		int got;
		usb_dec_feed(&s->dec, NULL, 0, &f, &got);
		if (!got) {
			return 0;
		}
		if (handle(s, &f) != 0) {
			return -1;
		}
	}
}
