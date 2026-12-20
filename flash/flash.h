/* SPDX-License-Identifier: MIT-0 */
/*
 * flash/: the only code in the recovery that writes to the phone's storage.
 *
 * What it may write is fixed here and nowhere else: BOOT and USERDATA. What it must never write is listed too, so that a
 * name that resolves to one of those devices is refused even when it is spelt like a writable one. Every decision is made
 * from two independent sources that must agree:
 *
 *   - the kernel's partition table (struct part: the GPT name the storage driver read for a device, its device identity,
 *     its first block and size, its unit), and
 *   - the by-name node a write would open (its device identity, from stat()).
 *
 * A write goes ahead only when the name is on the write list and on no never list, the table has the phone's identity
 * partitions (EFS and RADIO) under their own names, exactly one table entry has the name, the by-name node is that
 * entry's device and no other entry's, no never-listed partition shares a block with it, and its size is in the range a
 * real Galaxy S9 has for it. Then: the image is hashed before anything is written and must match the hash it came with;
 * it is written; it is read back from the device and hashed again. One writer at a time (flash_lock). There is no erase,
 * wipe, format, trim or discard operation in this interface, on purpose: nothing in the recovery can empty USERDATA.
 *
 * Portable C: the device side (flash/blkdev_xnu.c) and the tests' pretend phone (tests/fakedev.c) supply struct blkdev_ops.
 */
#ifndef SXR_FLASH_H
#define SXR_FLASH_H

#include <stddef.h>
#include <stdint.h>

#define PART_NAME_MAX 36

struct part {
	char name[PART_NAME_MAX + 1];   /* the GPT entry's name, as the storage driver read it */
	uint64_t dev;                   /* device identity: what stat() of its node says (st_rdev) */
	uint64_t first_block, blocks;   /* in block_size units */
	uint32_t block_size;
	uint32_t unit;                  /* UFS logical unit */
};

#define FLASH_TABLE_MAX 128

struct blkdev_ops {
	/* the kernel's table; 0 or an errno */
	int (*table)(void *ctx, struct part *out, unsigned max, unsigned *n);
	/* the device identity of the node a write to NAME would open (stat of /dev/rufs_NAME on the phone); 0 or an errno */
	int (*node)(void *ctx, const char *name, uint64_t *dev);
	int (*open)(void *ctx, uint64_t dev, int writable, void **h);
	int (*pread)(void *h, void *buf, size_t n, uint64_t off);         /* 0: all n bytes, else an errno */
	int (*pwrite)(void *h, const void *buf, size_t n, uint64_t off);
	int (*sync)(void *h);
	void (*close)(void *h);
	int (*lock)(void *ctx);         /* the one-writer lock: 0, or EBUSY when another writer holds it */
	void (*unlock)(void *ctx);
};

enum flash_err {
	FLASH_OK = 0,
	FLASH_NOT_WRITABLE,     /* not BOOT or USERDATA, or on a never list */
	FLASH_TABLE,            /* the table could not be read, or is not a Galaxy S9's */
	FLASH_NO_PART,          /* no such partition, or the name twice */
	FLASH_BENT,             /* the node does not lead to the table's device for the name, or another name shares it */
	FLASH_OVERLAP,          /* shares blocks with a never-listed partition */
	FLASH_SIZE,             /* the partition's size is not a believable BOOT/USERDATA, or the image does not fit */
	FLASH_ALIGN,            /* the image or the offset is not whole blocks */
	FLASH_HASH,             /* the image does not match the hash it came with: nothing written */
	FLASH_IO,               /* reading or writing failed */
	FLASH_READBACK,         /* written, but what was read back differs: the partition is suspect */
	FLASH_BUSY,             /* another writer holds the lock */
};

const char *flash_strerror(enum flash_err e);

/* the policy alone (flash/policy.c): no I/O */
int flash_name_writable(const char *name);      /* 1 for BOOT and USERDATA, exactly */
int flash_name_never(const char *name);         /* 1 for the never list (and any name containing "EFS") */
int flash_name_allowed(const char *const *write_list, size_t n, const char *name, const char **why);
enum flash_err flash_check(const struct part *table, unsigned n, const char *name, uint64_t node_dev,
    const struct part **out, const char **why);

/* a writer: resolved, locked, open */
struct flash {
	const struct blkdev_ops *ops;
	void *ctx;
	struct part part;
	void *h;
	int locked;
	char why[160];
};

enum flash_err flash_open(struct flash *f, const struct blkdev_ops *ops, void *ctx, const char *name);
void flash_close(struct flash *f);

/* the whole image at offset 0, its sha256 given: hashed, written, synced, read back, compared */
enum flash_err flash_write_image(struct flash *f, const void *img, size_t len, const uint8_t sha256[32]);
/* one piece at a byte offset (USERDATA's 64 MiB chunks), its sha256 given: the same steps */
enum flash_err flash_write_at(struct flash *f, uint64_t off, const void *buf, size_t len, const uint8_t sha256[32]);
/* sha256 of [off, off + len) read from the device */
enum flash_err flash_hash_range(const struct blkdev_ops *ops, void *ctx, const struct part *p, uint64_t off, uint64_t len,
    uint8_t out[32]);

/* "NAME <hex>\n" for every never-listed partition the table has, read only: compared before and after a write */
enum flash_err flash_protected_hashes(const struct blkdev_ops *ops, void *ctx, char *out, size_t cap);

#endif
