/* SPDX-License-Identifier: MIT-0 */
#include "fakedev.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* name, blocks of 4096 (scaled where the real partition is big), unit: a Galaxy S9 (SM-G960F) table's order and names */
static const struct { const char *name; uint64_t blocks; uint32_t unit; } s9[] = {
	{ "BOTA0", 1024, 0 }, { "BOTA1", 1024, 0 }, { "EFS", 5120, 0 }, { "CPEFS", 5120, 0 }, { "PARAM", 2048, 0 },
	{ "UP_PARAM", 512, 0 }, { "KEYSTORAGE", 128, 0 }, { "TIMA", 128, 0 }, { "BOOT", 11264, 0 },
	{ "RECOVERY", 13312, 0 }, { "RADIO", 12288, 0 }, { "PERSISTENT", 256, 0 }, { "STEADY", 256, 0 },
	{ "SEC_EFS", 5120, 0 }, { "CP_DEBUG", 1024, 0 }, { "NAD_REFER", 1024, 0 }, { "DQMDBG", 1024, 0 },
	{ "DTB", 2048, 0 }, { "DTBO", 2048, 0 }, { "OMR", 2048, 0 }, { "SYSTEM", 2048, 0 }, { "VENDOR", 2048, 0 },
	{ "CACHE", 2048, 0 }, { "HIDDEN", 2048, 0 }, { "USERDATA", 0, 0 },
};

void fakedev_s9(struct fakedev *d, uint64_t userdata_blocks)
{
	uint64_t lba = 6;
	memset(d, 0, sizeof(*d));
	for (size_t i = 0; i < sizeof(s9) / sizeof(s9[0]); i++) {
		struct fakepart *f = &d->part[d->n++];
		strcpy(f->p.name, s9[i].name);
		f->p.dev = 0x1d00 + i;          /* a major and the index, as a driver numbers its nodes */
		f->p.first_block = lba;
		f->p.blocks = s9[i].blocks ? s9[i].blocks : userdata_blocks;
		f->p.block_size = 4096;
		f->p.unit = s9[i].unit;
		lba += f->p.blocks;
		f->data = calloc(f->p.blocks, 4096);
		/* every partition starts out holding something of its own (USERDATA, 8 GiB of untouched zero pages, only
		 * its first block: the test machine does not have to hold it all) */
		for (uint64_t b = 0; b < (f->p.blocks > 65536 ? 1 : f->p.blocks) * 4096; b += 4096) {
			f->data[b] = (uint8_t)(0xa0 + i);
		}
		strcpy(d->node_name[d->nodes], s9[i].name);
		d->node_dev[d->nodes++] = f->p.dev;
	}
}

void fakedev_free(struct fakedev *d)
{
	for (unsigned i = 0; i < d->n; i++) {
		free(d->part[i].data);
	}
}

struct fakepart *fakedev_find(struct fakedev *d, const char *name)
{
	for (unsigned i = 0; i < d->n; i++) {
		if (strcmp(d->part[i].p.name, name) == 0) {
			return &d->part[i];
		}
	}
	return NULL;
}

void fakedev_bend(struct fakedev *d, const char *name, const char *to)
{
	struct fakepart *t = fakedev_find(d, to);
	for (unsigned i = 0; i < d->nodes; i++) {
		if (strcmp(d->node_name[i], name) == 0) {
			d->node_dev[i] = t->p.dev;
		}
	}
}

struct handle {
	struct fakedev *d;
	struct fakepart *f;
	int writable;
};

static int f_table(void *ctx, struct part *out, unsigned max, unsigned *n)
{
	struct fakedev *d = ctx;
	if (d->n > max) {
		return E2BIG;
	}
	for (unsigned i = 0; i < d->n; i++) {
		out[i] = d->part[i].p;
	}
	*n = d->n;
	return 0;
}

static int f_node(void *ctx, const char *name, uint64_t *dev)
{
	struct fakedev *d = ctx;
	for (unsigned i = 0; i < d->nodes; i++) {
		if (strcmp(d->node_name[i], name) == 0) {
			*dev = d->node_dev[i];
			return 0;
		}
	}
	return ENOENT;
}

static int f_open(void *ctx, uint64_t dev, int writable, void **h)
{
	struct fakedev *d = ctx;
	for (unsigned i = 0; i < d->n; i++) {
		if (d->part[i].p.dev == dev) {
			struct handle *x = malloc(sizeof(*x));
			x->d = d;
			x->f = &d->part[i];
			x->writable = writable;
			*h = x;
			return 0;
		}
	}
	return ENXIO;
}

static int f_pread(void *h, void *buf, size_t n, uint64_t off)
{
	struct handle *x = h;
	uint64_t size = x->f->p.blocks * x->f->p.block_size;
	if (off > size || n > size - off) {
		return EIO;
	}
	if (off % x->f->p.block_size || n % x->f->p.block_size) {
		return EINVAL;  /* a raw device moves whole blocks, as the phone's does */
	}
	memcpy(buf, x->f->data + off, n);
	return 0;
}

static int f_pwrite(void *h, const void *buf, size_t n, uint64_t off)
{
	struct handle *x = h;
	uint64_t size = x->f->p.blocks * x->f->p.block_size;
	if (!x->writable) {
		return EBADF;
	}
	if (off > size || n > size - off) {
		return EIO;
	}
	if (off % x->f->p.block_size || n % x->f->p.block_size) {
		return EINVAL;
	}
	memcpy(x->f->data + off, buf, n);
	if (x->d->corrupt_writes && n) {
		x->f->data[off + n / 2] ^= 0x10;
	}
	x->f->writes += n;
	return 0;
}

static int f_sync(void *h) { (void)h; return 0; }
static void f_close(void *h) { free(h); }

static int f_lock(void *ctx)
{
	struct fakedev *d = ctx;
	if (d->lock_held || d->locked) {
		return EBUSY;
	}
	d->locked = 1;
	return 0;
}

static void f_unlock(void *ctx) { ((struct fakedev *)ctx)->locked = 0; }

const struct blkdev_ops fakedev_ops = { f_table, f_node, f_open, f_pread, f_pwrite, f_sync, f_close, f_lock, f_unlock };
