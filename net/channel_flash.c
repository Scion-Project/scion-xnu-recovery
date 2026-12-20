/* SPDX-License-Identifier: MIT-0 */
#include "channel_flash.h"
#include <stdio.h>
#include <string.h>

static int use(struct channel_flash *cf, const char *name)
{
	if (cf->open_name && strcmp(cf->open_name, name) == 0) {
		return 0;
	}
	channel_flash_close(cf);
	enum flash_err e = flash_open(&cf->f, cf->ops, cf->ctx, name);
	if (e != FLASH_OK) {
		snprintf(cf->why, sizeof(cf->why), "%s: %.140s", name, cf->f.why[0] ? cf->f.why : flash_strerror(e));
		return -1;
	}
	cf->open_name = name;
	return 0;
}

static int ud_hash(void *c, uint64_t off, uint64_t len, uint8_t out[32])
{
	struct channel_flash *cf = c;
	return use(cf, "USERDATA") == 0 && flash_hash_range(cf->ops, cf->ctx, &cf->f.part, off, len, out) == FLASH_OK ? 0 : -1;
}

static int ud_write(void *c, uint64_t off, const uint8_t *buf, size_t len, const uint8_t sha[32])
{
	struct channel_flash *cf = c;
	if (use(cf, "USERDATA") != 0) {
		return -1;
	}
	enum flash_err e = flash_write_at(&cf->f, off, buf, len, sha);
	if (e != FLASH_OK) {
		snprintf(cf->why, sizeof(cf->why), "USERDATA: %.140s", cf->f.why[0] ? cf->f.why : flash_strerror(e));
		return -1;
	}
	return 0;
}

static int bt_hash(void *c, uint64_t len, uint8_t out[32])
{
	struct channel_flash *cf = c;
	return use(cf, "BOOT") == 0 && flash_hash_range(cf->ops, cf->ctx, &cf->f.part, 0, len, out) == FLASH_OK ? 0 : -1;
}

static int bt_write(void *c, const uint8_t *img, size_t len, const uint8_t sha[32])
{
	struct channel_flash *cf = c;
	if (use(cf, "BOOT") != 0) {
		return -1;
	}
	enum flash_err e = flash_write_image(&cf->f, img, len, sha);
	if (e != FLASH_OK) {
		snprintf(cf->why, sizeof(cf->why), "BOOT: %.140s", cf->f.why[0] ? cf->f.why : flash_strerror(e));
		return -1;
	}
	return 0;
}

int channel_flash_target(struct channel_flash *cf, const struct blkdev_ops *ops, void *ctx, uint64_t chunk_bytes,
    struct channel_target *t)
{
	memset(cf, 0, sizeof(*cf));
	cf->ops = ops, cf->ctx = ctx;
	if (use(cf, "USERDATA") != 0) {
		return -1;
	}
	*t = (struct channel_target){ cf, cf->f.part.blocks * cf->f.part.block_size, chunk_bytes, ud_hash, ud_write, bt_hash,
		bt_write };
	return 0;
}

void channel_flash_close(struct channel_flash *cf)
{
	if (cf->open_name) {
		flash_close(&cf->f);
		cf->open_name = 0;
	}
}
