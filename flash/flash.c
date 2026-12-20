/* SPDX-License-Identifier: MIT-0 */
/* The writer: flash_check()'s decision, the lock, hash before, write, read back (see flash.h). */
#include "flash.h"
#include "../common/crypto.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "../common/mutate.h"

#define IO_PIECE (1u << 20)
static uint8_t io_buf[IO_PIECE];

static void say(struct flash *f, const char *why)
{
	snprintf(f->why, sizeof(f->why), "%s", why);
}

enum flash_err flash_open(struct flash *f, const struct blkdev_ops *ops, void *ctx, const char *name)
{
	static struct part table[FLASH_TABLE_MAX];
	const struct part *p;
	const char *why = "";
	unsigned n = 0;
	uint64_t node = 0;
	enum flash_err e;

	memset(f, 0, sizeof(*f));
	f->ops = ops;
	f->ctx = ctx;
	/* the name first, before anything is asked of the device */
	if (!flash_name_writable(name) || flash_name_never(name)) {
		say(f, "only BOOT and USERDATA are ever written");
		return FLASH_NOT_WRITABLE;
	}
	if (SXR_CHECK(13) && ops->lock(ctx) != 0) {
		say(f, "another write is running");
		return FLASH_BUSY;
	}
	f->locked = 1;
	if (ops->table(ctx, table, FLASH_TABLE_MAX, &n) != 0 || n == 0 || n > FLASH_TABLE_MAX) {
		say(f, "the kernel's partition table could not be read");
		flash_close(f);
		return FLASH_TABLE;
	}
	if (ops->node(ctx, name, &node) != 0) {
		say(f, "there is no node for the partition");
		flash_close(f);
		return FLASH_NO_PART;
	}
	e = flash_check(table, n, name, node, &p, &why);
	if (e != FLASH_OK) {
		say(f, why);
		flash_close(f);
		return e;
	}
	f->part = *p;
	/* the device the TABLE names, never the node's: the two were just shown to be the same */
	if (ops->open(ctx, f->part.dev, 1, &f->h) != 0) {
		say(f, "the partition could not be opened");
		flash_close(f);
		return FLASH_IO;
	}
	return FLASH_OK;
}

void flash_close(struct flash *f)
{
	if (f->h) {
		f->ops->sync(f->h);
		f->ops->close(f->h);
		f->h = NULL;
	}
	if (f->locked) {
		f->ops->unlock(f->ctx);
		f->locked = 0;
	}
}

/* sha256 of [off, off + len): read in whole blocks (a raw device moves nothing smaller), hashed to the byte */
static enum flash_err hash_device(const struct blkdev_ops *ops, void *h, uint64_t off, uint64_t len, uint32_t bs,
    uint8_t out[32])
{
	struct sha256 s;

	if (bs == 0 || IO_PIECE % bs || off % bs) {
		return FLASH_ALIGN;
	}
	sha256_init(&s);
	while (len) {
		size_t take = len < IO_PIECE ? (size_t)len : IO_PIECE;
		size_t whole = (take + bs - 1) / bs * bs;
		if (ops->pread(h, io_buf, whole, off) != 0) {
			return FLASH_IO;
		}
		sha256_update(&s, io_buf, take);
		off += take;
		len -= take;
	}
	sha256_final(&s, out);
	return FLASH_OK;
}

enum flash_err flash_write_at(struct flash *f, uint64_t off, const void *buf, size_t len, const uint8_t want[32])
{
	uint64_t size = f->part.blocks * f->part.block_size;
	uint8_t got[32];
	const uint8_t *p = buf;

	if (!f->h) {
		say(f, "not open");
		return FLASH_IO;
	}
	if (SXR_CHECK(9) && (len == 0 || off > size || len > size - off)) {
		say(f, "the image does not fit the partition");
		return FLASH_SIZE;
	}
	if (SXR_CHECK(10) && (off % f->part.block_size || len % f->part.block_size)) {
		say(f, "the image is not whole blocks of the partition");
		return FLASH_ALIGN;
	}
	/* hashed before anything is written: a damaged or wrong image never reaches the flash */
	sha256(buf, len, got);
	if (SXR_CHECK(11) && !ct_equal(got, want, 32)) {
		say(f, "the image does not match its sha256: nothing written");
		return FLASH_HASH;
	}
	for (size_t done = 0; done < len;) {
		size_t take = len - done < IO_PIECE ? len - done : IO_PIECE;
		if (f->ops->pwrite(f->h, p + done, take, off + done) != 0) {
			say(f, "a write failed part way: the partition is suspect");
			return FLASH_IO;
		}
		done += take;
	}
	if (f->ops->sync(f->h) != 0) {
		say(f, "the device did not confirm the write");
		return FLASH_IO;
	}
	/* read back from the device, not from any copy of ours */
	if (hash_device(f->ops, f->h, off, len, f->part.block_size, got) != FLASH_OK) {
		say(f, "the read-back failed: the partition is suspect");
		return FLASH_IO;
	}
	if (SXR_CHECK(12) && !ct_equal(got, want, 32)) {
		say(f, "written, but the read-back differs: the partition is suspect, do not reboot");
		return FLASH_READBACK;
	}
	return FLASH_OK;
}

/*
 * The whole image at offset 0. A boot.img need not be whole blocks: then its last block is what the device holds
 * there with the image's tail laid over it, and the read-back hashes exactly the image's bytes from the device.
 */
enum flash_err flash_write_image(struct flash *f, const void *img, size_t len, const uint8_t sha[32])
{
	static uint8_t last[IO_PIECE];
	uint32_t bs = f->part.block_size;
	size_t whole = bs ? len - len % bs : len, tail = len - whole;
	uint64_t size = f->part.blocks * f->part.block_size;
	uint8_t got[32];

	if (tail == 0) {
		return flash_write_at(f, 0, img, len, sha);
	}
	if (!f->h) {
		say(f, "not open");
		return FLASH_IO;
	}
	if (SXR_CHECK(9) && (whole + bs > size || bs > sizeof(last))) {
		say(f, "the image does not fit the partition");
		return FLASH_SIZE;
	}
	sha256(img, len, got);
	if (SXR_CHECK(11) && !ct_equal(got, sha, 32)) {
		say(f, "the image does not match its sha256: nothing written");
		return FLASH_HASH;
	}
	if (f->ops->pread(f->h, last, bs, whole) != 0) {
		say(f, "the last block could not be read: nothing written");
		return FLASH_IO;
	}
	memcpy(last, (const uint8_t *)img + whole, tail);
	for (size_t done = 0; done < whole;) {
		size_t take = whole - done < IO_PIECE ? whole - done : IO_PIECE;
		if (f->ops->pwrite(f->h, (const uint8_t *)img + done, take, done) != 0) {
			say(f, "a write failed part way: the partition is suspect");
			return FLASH_IO;
		}
		done += take;
	}
	if (f->ops->pwrite(f->h, last, bs, whole) != 0 || f->ops->sync(f->h) != 0) {
		say(f, "the last block's write was not confirmed: the partition is suspect");
		return FLASH_IO;
	}
	if (hash_device(f->ops, f->h, 0, len, bs, got) != FLASH_OK) {
		say(f, "the read-back failed: the partition is suspect");
		return FLASH_IO;
	}
	if (SXR_CHECK(12) && !ct_equal(got, sha, 32)) {
		say(f, "written, but the read-back differs: the partition is suspect, do not reboot");
		return FLASH_READBACK;
	}
	return FLASH_OK;
}

enum flash_err flash_hash_range(const struct blkdev_ops *ops, void *ctx, const struct part *p, uint64_t off, uint64_t len,
    uint8_t out[32])
{
	void *h;
	enum flash_err e;

	if (off > p->blocks * p->block_size || len > p->blocks * p->block_size - off) {
		return FLASH_SIZE;
	}
	if (ops->open(ctx, p->dev, 0, &h) != 0) {
		return FLASH_IO;
	}
	e = hash_device(ops, h, off, len, p->block_size, out);
	ops->close(h);
	return e;
}

enum flash_err flash_protected_hashes(const struct blkdev_ops *ops, void *ctx, char *out, size_t cap)
{
	static struct part table[FLASH_TABLE_MAX];
	unsigned n = 0;
	size_t used = 0;

	if (cap) {
		out[0] = 0;
	}
	if (ops->table(ctx, table, FLASH_TABLE_MAX, &n) != 0 || n > FLASH_TABLE_MAX) {
		return FLASH_TABLE;
	}
	for (unsigned i = 0; i < n; i++) {
		uint8_t h[32];
		char hex[65];
		if (!flash_name_never(table[i].name)) {
			continue;
		}
		if (flash_hash_range(ops, ctx, &table[i], 0, table[i].blocks * table[i].block_size, h) != FLASH_OK) {
			return FLASH_IO;
		}
		hex_encode(h, 32, hex);
		int w = snprintf(out + used, cap - used, "%s %s\n", table[i].name, hex);
		if (w < 0 || (size_t)w >= cap - used) {
			return FLASH_SIZE;
		}
		used += (size_t)w;
	}
	return FLASH_OK;
}
