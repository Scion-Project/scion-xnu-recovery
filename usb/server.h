/* SPDX-License-Identifier: MIT-0 */
/*
 * The device side of the USB protocol (usb/proto.h, docs/USB-PROTOCOL.md): what the gate's install needs, in place of
 * adb and TWRP. The host never names a partition: it says BOOT or USERDATA by number, and every write goes through
 * flash/, which re-checks the hash, writes, and reads back.
 */
#ifndef SXR_USB_SERVER_H
#define SXR_USB_SERVER_H
#include "proto.h"
#include "../flash/flash.h"

struct usb_env {
	const struct blkdev_ops *ops;           /* the phone's storage, for flash/ */
	void *ops_ctx;
	uint64_t chunk_bytes;                   /* ROOT_CHUNK_BYTES */
	uint8_t *piece; size_t piece_cap;       /* one chunk, or boot.img */
	const char *device;                     /* "SM-G960F" ... for HELLO */
	const char *version;
	void *ctx;
	long (*write)(void *ctx, const void *buf, size_t n);   /* to the host */
	int (*reboot)(void *ctx, int target);                   /* 0 system, 1 recovery, 2 download */
	const char *(*log)(void *ctx);                          /* the log's tail, for USB_LOG */
	void (*progress)(void *ctx, const char *what, uint64_t done, uint64_t total);  /* the UI's progress screen */
	/* whoever holds the phone allowed writes (the USB page's confirm): BEGIN is refused until then. NULL: allowed */
	int (*may_write)(void *ctx);
};

struct usb_server {
	struct usb_env env;
	struct usb_dec dec;
	int target;                             /* the piece being received: -1 none */
	uint32_t index;
	uint64_t len, got;
	uint8_t sha[32];
	uint64_t frames, errors;
	uint8_t out[USB_HDR + USB_MAX_PAYLOAD + 4];
};

void usb_server_init(struct usb_server *s, const struct usb_env *env);
/* bytes from the host; replies are written as frames complete. 0, or -1 when the host side is gone. */
int usb_server_feed(struct usb_server *s, const uint8_t *p, size_t n);
#endif
