/* SPDX-License-Identifier: MIT-0 */
/*
 * flash/'s storage on the phone (struct blkdev_ops): the kernel's partition table from a sysctl and the raw nodes
 * /dev/rufs_<NAME> (plat/abi.h, the "rufs" gap). When the kernel has neither, every operation fails and nothing can be
 * written: the recovery says so on its screens instead of guessing at device numbers.
 *
 * open() is given a device identity, not a name: it opens the node whose table entry has that identity and checks with
 * fstat() that the node it got is that device, so a node swapped between the check and the open is refused.
 */
#include "flash.h"
#include "../plat/abi.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <unistd.h>

struct xnu_h { int fd; };
static struct xnu_h handles[4];
static int lock_fd = -1;

static int x_table(void *ctx, struct part *out, unsigned max, unsigned *n)
{
	static struct abi_part raw[FLASH_TABLE_MAX];
	size_t len = sizeof(raw);
	(void)ctx;
	*n = 0;
	if (sysctlbyname(ABI_PARTS_SYSCTL, raw, &len, 0, 0) != 0) {
		return errno ? errno : ENOENT;
	}
	if (len % sizeof(raw[0]) != 0) {
		return EINVAL;
	}
	for (size_t i = 0; i < len / sizeof(raw[0]) && *n < max; i++) {
		struct part *p = &out[(*n)++];
		memset(p, 0, sizeof(*p));
		raw[i].name[sizeof(raw[i].name) - 1] = 0;
		if (strlen(raw[i].name) > PART_NAME_MAX) {
			return EINVAL;
		}
		strcpy(p->name, raw[i].name);
		p->dev = raw[i].dev, p->first_block = raw[i].first_block, p->blocks = raw[i].blocks;
		p->block_size = raw[i].block_size, p->unit = raw[i].unit;
	}
	return 0;
}

static int node_path(const char *name, char *out, size_t cap)
{
	size_t pl = strlen(ABI_RUFS_PREFIX), nl = strlen(name);
	if (pl + nl + 1 > cap || strchr(name, '/') || strstr(name, "..")) {
		return EINVAL;
	}
	memcpy(out, ABI_RUFS_PREFIX, pl);
	memcpy(out + pl, name, nl + 1);
	return 0;
}

static int x_node(void *ctx, const char *name, uint64_t *dev)
{
	char path[64];
	struct stat st;
	(void)ctx;
	if (node_path(name, path, sizeof(path)) != 0) {
		return EINVAL;
	}
	if (stat(path, &st) != 0) {
		return errno ? errno : ENOENT;
	}
	if (!S_ISCHR(st.st_mode)) {
		return ENODEV;
	}
	*dev = (uint64_t)st.st_rdev;
	return 0;
}

static int x_open(void *ctx, uint64_t dev, int writable, void **h)
{
	static struct part t[FLASH_TABLE_MAX];
	unsigned n = 0;
	int e = x_table(ctx, t, FLASH_TABLE_MAX, &n);
	if (e) {
		return e;
	}
	for (unsigned i = 0; i < n; i++) {
		if (t[i].dev != dev) {
			continue;
		}
		char path[64];
		struct stat st;
		if (node_path(t[i].name, path, sizeof(path)) != 0) {
			return EINVAL;
		}
		int fd = open(path, writable ? O_RDWR : O_RDONLY);
		if (fd < 0) {
			return errno ? errno : EIO;
		}
		if (fstat(fd, &st) != 0 || !S_ISCHR(st.st_mode) || (uint64_t)st.st_rdev != dev) {
			close(fd);
			return EXDEV;   /* the node changed under us */
		}
		for (unsigned k = 0; k < sizeof(handles) / sizeof(handles[0]); k++) {
			if (handles[k].fd == 0) {
				handles[k].fd = fd + 1;
				*h = &handles[k];
				return 0;
			}
		}
		close(fd);
		return EMFILE;
	}
	return ENODEV;
}

static int x_pread(void *h, void *buf, size_t n, uint64_t off)
{
	int fd = ((struct xnu_h *)h)->fd - 1;
	for (size_t done = 0; done < n;) {
		ssize_t r = pread(fd, (uint8_t *)buf + done, n - done, (off_t)(off + done));
		if (r <= 0) {
			return r < 0 ? errno : EIO;
		}
		done += (size_t)r;
	}
	return 0;
}

static int x_pwrite(void *h, const void *buf, size_t n, uint64_t off)
{
	int fd = ((struct xnu_h *)h)->fd - 1;
	for (size_t done = 0; done < n;) {
		ssize_t r = pwrite(fd, (const uint8_t *)buf + done, n - done, (off_t)(off + done));
		if (r <= 0) {
			return r < 0 ? errno : EIO;
		}
		done += (size_t)r;
	}
	return 0;
}

static int x_sync(void *h)
{
	int fd = ((struct xnu_h *)h)->fd - 1;
	return fsync(fd) == 0 ? 0 : errno;
}

static void x_close(void *h)
{
	struct xnu_h *x = h;
	if (x->fd) {
		close(x->fd - 1);
		x->fd = 0;
	}
}

/* one writer: an exclusive open of a file on the RAM disk, which a crashed writer's death releases */
static int x_lock(void *ctx)
{
	(void)ctx;
	if (lock_fd >= 0) {
		return EBUSY;
	}
	lock_fd = open("/var/run/sxr-flash.lock", O_RDWR | O_CREAT | O_EXLOCK | O_NONBLOCK, 0600);
	return lock_fd >= 0 ? 0 : EBUSY;
}

static void x_unlock(void *ctx)
{
	(void)ctx;
	if (lock_fd >= 0) {
		close(lock_fd);
		lock_fd = -1;
	}
}

const struct blkdev_ops blkdev_xnu_ops = { x_table, x_node, x_open, x_pread, x_pwrite, x_sync, x_close, x_lock, x_unlock };
