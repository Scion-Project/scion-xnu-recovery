/* SPDX-License-Identifier: MIT-0 */
#include "proto.h"
#include <string.h>

uint32_t crc32_ieee(uint32_t crc, const void *p, size_t n)
{
	const uint8_t *b = p;
	crc = ~crc;
	while (n--) {
		crc ^= *b++;
		for (int k = 0; k < 8; k++) {
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
		}
	}
	return ~crc;
}

size_t usb_frame(uint8_t *out, uint8_t type, uint8_t flags, uint16_t seq, const void *payload, uint32_t len)
{
	memcpy(out, USB_MAGIC, 4);
	out[4] = type;
	out[5] = flags;
	out[6] = (uint8_t)seq;
	out[7] = (uint8_t)(seq >> 8);
	put_le32(out + 8, len);
	if (len) {
		memmove(out + USB_HDR, payload, len);
	}
	put_le32(out + USB_HDR + len, crc32_ieee(0, out + 4, USB_HDR - 4 + len));
	return USB_HDR + len + 4;
}

void usb_dec_init(struct usb_dec *d)
{
	memset(d, 0, sizeof(*d));
}

/* drop k bytes from the front */
static void shift(struct usb_dec *d, size_t k, int count)
{
	memmove(d->buf, d->buf + k, d->have - k);
	d->have -= k;
	if (count) {
		d->dropped += k;
	}
}

size_t usb_dec_feed(struct usb_dec *d, const uint8_t *p, size_t n, struct usb_frame_in *f, int *got)
{
	size_t used = 0;

	*got = 0;
	if (d->pending) {
		shift(d, d->pending, 0);
		d->pending = 0;
	}
	for (;;) {
		/* find the magic: everything before it is console text */
		size_t m = 0;
		while (m < d->have && !(d->have - m >= 4 ? memcmp(d->buf + m, USB_MAGIC, 4) == 0 :
		    memcmp(d->buf + m, USB_MAGIC, d->have - m) == 0)) {
			m++;
		}
		if (m) {
			shift(d, m, 1);
		}
		if (d->have >= USB_HDR) {
			uint32_t len = get_le32(d->buf + 8);
			if (len > USB_MAX_PAYLOAD) {
				shift(d, 1, 1);         /* not a frame after all: look for the next magic */
				continue;
			}
			size_t total = USB_HDR + len + 4;
			if (d->have >= total) {
				if (crc32_ieee(0, d->buf + 4, USB_HDR - 4 + len) != get_le32(d->buf + USB_HDR + len)) {
					d->bad_crc++;
					shift(d, 1, 1);
					continue;
				}
				f->type = d->buf[4];
				f->flags = d->buf[5];
				f->seq = (uint16_t)(d->buf[6] | d->buf[7] << 8);
				f->len = len;
				f->payload = d->buf + USB_HDR;
				*got = 1;
				d->pending = total;     /* it stays in buf until the next call */
				return used;
			}
		}
		if (used == n) {
			return used;
		}
		size_t take = sizeof(d->buf) - d->have;
		if (take > n - used) {
			take = n - used;
		}
		memcpy(d->buf + d->have, p + used, take);
		d->have += take;
		used += take;
	}
}
