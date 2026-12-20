/* SPDX-License-Identifier: MIT-0 */
/*
 * A pretend Galaxy S9 for the flash tests: a partition table shaped like a real starlte's (names, order, units, sizes
 * scaled down where the real one would not fit in memory), each partition a buffer, and the by-name nodes as a map
 * that a test can bend (a name pointing at another partition's device, two names on one device). Faults: a write
 * that lands differently from what was asked (the read-back must notice), a lock held by somebody else.
 */
#ifndef SXR_FAKEDEV_H
#define SXR_FAKEDEV_H
#include "../flash/flash.h"

struct fakepart {
	struct part p;
	uint8_t *data;          /* p.blocks * p.block_size bytes */
	uint64_t writes;        /* bytes written to it */
};

struct fakedev {
	struct fakepart part[48];
	unsigned n;
	char node_name[48][PART_NAME_MAX + 1];  /* the by-name map: node_name[i] -> node_dev[i] */
	uint64_t node_dev[48];
	unsigned nodes;
	int corrupt_writes;     /* flip a bit in every write as it lands */
	int lock_held;          /* another writer has the lock */
	int locked;
};

void fakedev_s9(struct fakedev *d, uint64_t userdata_blocks);   /* the table; nodes as the names say */
void fakedev_free(struct fakedev *d);
struct fakepart *fakedev_find(struct fakedev *d, const char *name);
void fakedev_bend(struct fakedev *d, const char *name, const char *to);   /* node NAME -> TO's device */
extern const struct blkdev_ops fakedev_ops;
#endif
