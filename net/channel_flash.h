/* SPDX-License-Identifier: MIT-0 */
/* A channel_target (net/channel.h) that writes through flash/: the recovery's Wi-Fi install. */
#ifndef SXR_CHANNEL_FLASH_H
#define SXR_CHANNEL_FLASH_H
#include "channel.h"
#include "../flash/flash.h"

struct channel_flash {
	const struct blkdev_ops *ops;
	void *ctx;
	struct flash f;                 /* the open writer: USERDATA or BOOT, never both (flash/ has one writer) */
	const char *open_name;
	char why[160];
};
/* fills t; USERDATA is opened (and its size read) now. 0, or -1 with cf->why */
int channel_flash_target(struct channel_flash *cf, const struct blkdev_ops *ops, void *ctx, uint64_t chunk_bytes,
    struct channel_target *t);
void channel_flash_close(struct channel_flash *cf);
#endif
