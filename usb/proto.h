/* SPDX-License-Identifier: MIT-0 */
/*
 * The recovery's USB protocol: frames over the phone's USB serial (CDC-ACM) line, which the kernel also prints its
 * console to. Each frame carries a magic and a CRC-32, so the decoder finds frames among console text and drops
 * anything damaged; docs/USB-PROTOCOL.md is the specification.
 *
 *   "SXRU" | type u8 | flags u8 | seq u16 | len u32 | payload[len] | crc32 u32      (little endian; the CRC is
 *                                                                                    IEEE 802.3's, over type..payload)
 */
#ifndef SXR_USB_PROTO_H
#define SXR_USB_PROTO_H
#include <stddef.h>
#include <stdint.h>

#define USB_MAGIC "SXRU"
#define USB_HDR 12
#define USB_MAX_PAYLOAD (256u << 10)
#define USB_FRAME_MAX (USB_HDR + USB_MAX_PAYLOAD + 4)

enum usb_type {
	USB_HELLO = 1,          /* -> "key=value" lines: protocol, device, sizes */
	USB_PROT = 2,           /* -> "NAME sha256" lines for every never-written partition */
	USB_CHUNK_HASHES = 3,   /* {first u32, count u32} -> count sha256s of USERDATA's chunks */
	USB_BEGIN = 4,          /* {target u8, index u32, len u64, sha256[32]}: a piece is coming */
	USB_DATA = 5,           /* {offset u64, bytes...}: the next bytes of the piece */
	USB_END = 6,            /* the piece is complete: check, write, read back */
	USB_BOOT_HASH = 7,      /* {len u64} -> sha256 of BOOT's first len bytes */
	USB_VERIFY = 8,         /* {count u32, identity sha256[32]}: USERDATA's chunks, re-hashed, against the identity */
	USB_REBOOT = 9,         /* {target u8: 0 system, 1 recovery, 2 download} */
	USB_LOG = 10,           /* -> the recovery's log */
	USB_READ = 11,          /* {offset u64, len u32}: USERDATA's bytes, for a backup of the root (read only) */
};
#define USB_F_REPLY 1
#define USB_F_ERROR 2           /* a reply whose payload is the reason, a sentence */

enum usb_target { USB_T_BOOT = 0, USB_T_USERDATA = 1 };

uint32_t crc32_ieee(uint32_t crc, const void *p, size_t n);
/* a whole frame into out (cap >= USB_HDR + len + 4); its length */
size_t usb_frame(uint8_t *out, uint8_t type, uint8_t flags, uint16_t seq, const void *payload, uint32_t len);

struct usb_frame_in {
	uint8_t type, flags;
	uint16_t seq;
	uint32_t len;
	const uint8_t *payload;
};
/* the decoder: bytes in, whole frames out; anything else (console text, damaged frames) counted and dropped */
struct usb_dec {
	uint8_t buf[USB_FRAME_MAX];
	size_t have;
	size_t pending;         /* the frame last returned, dropped at the next call */
	uint64_t dropped;       /* bytes that were not part of a good frame */
	uint64_t bad_crc;
};
void usb_dec_init(struct usb_dec *d);
/* feed up to n bytes; returns how many were consumed. When *got is 1 a frame is in f (valid until the next call). */
size_t usb_dec_feed(struct usb_dec *d, const uint8_t *p, size_t n, struct usb_frame_in *f, int *got);

static inline uint32_t get_le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint64_t get_le64(const uint8_t *p) { return get_le32(p) | (uint64_t)get_le32(p + 4) << 32; }
static inline void put_le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static inline void put_le64(uint8_t *p, uint64_t v) { put_le32(p, (uint32_t)v); put_le32(p + 4, (uint32_t)(v >> 32)); }
#endif
