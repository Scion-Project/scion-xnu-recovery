/* SPDX-License-Identifier: MIT-0 */
/* The USB framing (console text around frames, damage, resync) and the device server against the pretend S9. */
#include "../usb/server.h"
#include "../common/crypto.h"
#include "../common/manifest.h"
#include "fakedev.h"
#include "check.h"

#include <stdlib.h>

#define UD_BLOCKS ((8ull << 30) / 4096)
#define CHUNK (64u << 10)

static struct fakedev d;
static struct usb_server srv;
static uint8_t piece[256 << 10];
static uint8_t replies[1 << 20];
static size_t rlen;
static int rebooted = -1;

static long w_host(void *ctx, const void *buf, size_t n)
{
	(void)ctx;
	if (rlen + n > sizeof(replies)) {
		return -1;
	}
	memcpy(replies + rlen, buf, n);
	rlen += n;
	return (long)n;
}
static int do_reboot(void *ctx, int t) { (void)ctx; rebooted = t; return 0; }
static int allowed;
static int deny(void *ctx) { (void)ctx; return allowed; }
static const char *log_tail(void *ctx) { (void)ctx; return "line one\nline two\n"; }

/* the host side: send a request, decode the one reply */
static uint16_t seq;
static struct usb_frame_in rep;
static uint8_t rep_payload[USB_MAX_PAYLOAD + 1];
static uint8_t frame[USB_FRAME_MAX];

static int req(uint8_t type, const void *p, uint32_t n)
{
	struct usb_dec dec;
	int got = 0;
	rlen = 0;
	size_t fl = usb_frame(frame, type, 0, ++seq, p, n);
	if (usb_server_feed(&srv, frame, fl) != 0) {
		return -100;
	}
	usb_dec_init(&dec);
	usb_dec_feed(&dec, replies, rlen, &rep, &got);
	if (!got) {
		usb_dec_feed(&dec, NULL, 0, &rep, &got);
	}
	if (!got || rep.seq != seq || rep.type != type || !(rep.flags & USB_F_REPLY)) {
		return -101;
	}
	memcpy(rep_payload, rep.payload, rep.len);
	rep_payload[rep.len] = 0;
	return (rep.flags & USB_F_ERROR) ? -1 : 0;
}

static int begin(int target, uint32_t index, uint64_t len, const uint8_t sha[32])
{
	uint8_t b[45];
	b[0] = (uint8_t)target;
	put_le32(b + 1, index);
	put_le64(b + 5, len);
	memcpy(b + 13, sha, 32);
	return req(USB_BEGIN, b, sizeof(b));
}

static int data(uint64_t off, const uint8_t *p, uint32_t n)
{
	static uint8_t b[8 + USB_MAX_PAYLOAD];
	put_le64(b, off);
	memcpy(b + 8, p, n);
	return req(USB_DATA, b, 8 + n);
}

/* a whole piece in two DATA frames */
static int send_piece(int target, uint32_t index, const uint8_t *p, uint64_t len, const uint8_t sha[32])
{
	if (begin(target, index, len, sha) != 0) {
		return -1;
	}
	uint32_t half = (uint32_t)(len / 2);
	if (data(0, p, half) != 0 || data(half, p + half, (uint32_t)(len - half)) != 0) {
		return -2;
	}
	return req(USB_END, NULL, 0);
}

static uint64_t ud_writes(void) { return fakedev_find(&d, "USERDATA")->writes; }

static void setup(void)
{
	fakedev_free(&d);
	fakedev_s9(&d, UD_BLOCKS);
	struct usb_env env = { &fakedev_ops, &d, CHUNK, piece, sizeof(piece), "SM-G960F", "test", NULL, w_host,
		do_reboot, log_tail, NULL, NULL };
	usb_server_init(&srv, &env);
}

int main(void)
{
	static uint8_t chunk[CHUNK], sha[32];
	struct usb_dec dec;
	struct usb_frame_in f;
	int got;

	/* framing: a frame among console text, fed a byte at a time */
	{
		static uint8_t stream[4096];
		size_t n = 0;
		n += (size_t)sprintf((char *)stream, "usb> [  12.3] SXR boot ... SXRU looks like a magic\n");
		n += usb_frame(stream + n, USB_HELLO, 0, 7, "abc", 3);
		n += (size_t)sprintf((char *)stream + n, "more console\n");
		size_t bad = n;
		n += usb_frame(stream + n, USB_LOG, 0, 8, "damaged", 7);
		stream[bad + USB_HDR + 2] ^= 1;         /* the CRC no longer matches */
		n += usb_frame(stream + n, USB_PROT, 0, 9, NULL, 0);
		/* a magic with an impossible length, then a good frame right after */
		memcpy(stream + n, "SXRU\x01\x00\x00\x00\xff\xff\xff\x7f", 12);
		n += 12;
		n += usb_frame(stream + n, USB_REBOOT, 0, 10, "\x01", 1);
		usb_dec_init(&dec);
		int seen[16] = { 0 }, frames = 0;
		for (size_t i = 0; i < n; i++) {
			usb_dec_feed(&dec, stream + i, 1, &f, &got);
			while (got) {
				seen[f.seq & 15]++;
				frames++;
				CHECK(f.seq != 7 || (f.len == 3 && memcmp(f.payload, "abc", 3) == 0));
				usb_dec_feed(&dec, NULL, 0, &f, &got);
			}
		}
		CHECK(frames == 3 && seen[7] == 1 && seen[8] == 0 && seen[9] == 1 && seen[10] == 1);
		CHECK(dec.bad_crc == 1 && dec.dropped > 50);
		/* all of it at once: the same frames */
		usb_dec_init(&dec);
		frames = 0;
		size_t at = 0;
		while (at < n) {
			at += usb_dec_feed(&dec, stream + at, n - at, &f, &got);
			frames += got;
		}
		for (usb_dec_feed(&dec, NULL, 0, &f, &got); got; usb_dec_feed(&dec, NULL, 0, &f, &got)) {
			frames++;
		}
		CHECK(frames == 3);
		CHECK(crc32_ieee(0, "123456789", 9) == 0xcbf43926u);
	}

	setup();
	CHECK(req(USB_HELLO, NULL, 0) == 0 && strstr((char *)rep_payload, "protocol=sxr-usb 1\n") &&
	    strstr((char *)rep_payload, "chunk_bytes=65536\n") && strstr((char *)rep_payload, "boot_bytes=46137344\n"));
	CHECK(req(USB_PROT, NULL, 0) == 0 && strstr((char *)rep_payload, "\nEFS ") && strstr((char *)rep_payload, "RADIO ") &&
	    !strstr((char *)rep_payload, "BOOT ") && !strstr((char *)rep_payload, "USERDATA "));
	char prot_before[8192];
	strcpy(prot_before, (char *)rep_payload);
	CHECK(req(USB_LOG, NULL, 0) == 0 && strcmp((char *)rep_payload, "line one\nline two\n") == 0);
	CHECK(req(99, NULL, 0) == -1);

	/* a chunk written: the chunk hash before and after */
	for (size_t i = 0; i < CHUNK; i++) {
		chunk[i] = (uint8_t)(i * 13 + 1);
	}
	sha256(chunk, CHUNK, sha);
	uint8_t hreq[8];
	put_le32(hreq, 3);
	put_le32(hreq + 4, 2);
	CHECK(req(USB_CHUNK_HASHES, hreq, 8) == 0 && rep.len == 64 && memcmp(rep_payload, sha, 32) != 0);
	CHECK(send_piece(USB_T_USERDATA, 3, chunk, CHUNK, sha) == 0);
	CHECK(memcmp(fakedev_find(&d, "USERDATA")->data + 3 * CHUNK, chunk, CHUNK) == 0);
	CHECK(req(USB_CHUNK_HASHES, hreq, 8) == 0 && memcmp(rep_payload, sha, 32) == 0);
	put_le32(hreq, (uint32_t)(UD_BLOCKS * 4096 / CHUNK));   /* past the end */
	put_le32(hreq + 4, 1);
	CHECK(req(USB_CHUNK_HASHES, hreq, 8) == -1);

	/* READ: USERDATA's bytes back, for a backup; nothing outside it */
	{
		uint8_t r[12];
		put_le64(r, 3 * CHUNK + 100);
		put_le32(r + 8, 5000);
		CHECK(req(USB_READ, r, 12) == 0 && rep.len == 5000 && memcmp(rep_payload, chunk + 100, 5000) == 0);
		put_le64(r, UD_BLOCKS * 4096 - 10);
		put_le32(r + 8, 11);
		CHECK(req(USB_READ, r, 12) == -1);
		put_le32(r + 8, USB_MAX_PAYLOAD + 1);
		put_le64(r, 0);
		CHECK(req(USB_READ, r, 12) == -1);
	}
	/* VERIFY: the identity of chunks 0..3 as the phone has them; (check 64) a wrong one refused */
	{
		uint8_t hs[4][32], v[36];
		struct chunk_list cl = { 4, hs, 4 };
		for (int i = 0; i < 4; i++) {
			sha256(fakedev_find(&d, "USERDATA")->data + (size_t)i * CHUNK, CHUNK, hs[i]);
		}
		put_le32(v, 4);
		chunks_identity(&cl, v + 4);
		CHECK(req(USB_VERIFY, v, 36) == 0);
		v[10] ^= 1;
		CHECK(req(USB_VERIFY, v, 36) == -1 && strstr((char *)rep_payload, "VERIFY"));
	}

	/* (check 60) a piece that is not its BEGIN's sha256: nothing written */
	{
		uint64_t w = ud_writes();
		uint8_t wrong[32];
		memcpy(wrong, sha, 32);
		wrong[0] ^= 1;
		CHECK(send_piece(USB_T_USERDATA, 4, chunk, CHUNK, wrong) == -1 && ud_writes() == w);
		/* refused by the server's own check, before flash/ (whose check 11 would refuse it too) is reached: the
		 * host is told the piece was damaged on the way and sends it again */
		CHECK(strstr((char *)rep_payload, "not the sha256 BEGIN gave") != NULL);
	}
	/* (check 61) DATA with a gap */
	{
		uint64_t w = ud_writes();
		CHECK(begin(USB_T_USERDATA, 4, CHUNK, sha) == 0);
		CHECK(data(0, chunk, 1000) == 0);
		CHECK(data(2000, chunk + 2000, 1000) == -1);
		CHECK(req(USB_END, NULL, 0) == -1 && ud_writes() == w);
	}
	/* (check 61) DATA repeating bytes already sent (an overlap) */
	{
		uint64_t w = ud_writes();
		CHECK(begin(USB_T_USERDATA, 4, CHUNK, sha) == 0);
		CHECK(data(0, chunk, CHUNK / 2) == 0);
		CHECK(data(100, chunk + 100, CHUNK - 100) == -1);
		CHECK(req(USB_END, NULL, 0) == -1 && ud_writes() == w);
	}
	/* (check 62) DATA past the piece's length (a piece shorter than the buffer) */
	{
		static uint8_t bootimg[100 << 10];
		uint8_t bs[32];
		uint64_t bw = fakedev_find(&d, "BOOT")->writes;
		for (size_t i = 0; i < sizeof(bootimg); i++) {
			bootimg[i] = (uint8_t)(i ^ 0x5a);
		}
		sha256(bootimg, 8192, bs);
		CHECK(begin(USB_T_BOOT, 0, 8192, bs) == 0);
		CHECK(data(0, bootimg, 12288) == -1);
		CHECK(req(USB_END, NULL, 0) == -1 && fakedev_find(&d, "BOOT")->writes == bw);
	}
	/* (check 63) END before every byte came */
	{
		uint64_t w = ud_writes();
		CHECK(begin(USB_T_USERDATA, 4, CHUNK, sha) == 0);
		CHECK(data(0, chunk, CHUNK / 2) == 0);
		CHECK(req(USB_END, NULL, 0) == -1 && ud_writes() == w);
	}
	/* (check 65) a chunk in USERDATA's last 64 MiB */
	CHECK(begin(USB_T_USERDATA, (uint32_t)((UD_BLOCKS * 4096 - (32u << 20)) / CHUNK), CHUNK, sha) == -1);
	CHECK(begin(USB_T_USERDATA, (uint32_t)((UD_BLOCKS * 4096 - (64u << 20)) / CHUNK) - 1, CHUNK, sha) == 0);
	/* no other target exists; a USERDATA piece is a whole chunk */
	CHECK(begin(2, 0, CHUNK, sha) == -1 && begin(255, 0, CHUNK, sha) == -1);
	CHECK(begin(USB_T_USERDATA, 0, CHUNK - 4096, sha) == -1);
	CHECK(req(USB_DATA, "\0\0\0\0\0\0\0\0x", 9) == -1);     /* the failed BEGIN left no piece open */

	/* BOOT: written, read back, hashed */
	{
		static uint8_t img[200 << 10];
		uint8_t bs[32], l[8];
		for (size_t i = 0; i < sizeof(img); i++) {
			img[i] = (uint8_t)(i * 3);
		}
		sha256(img, sizeof(img), bs);
		put_le64(l, sizeof(img));
		CHECK(req(USB_BOOT_HASH, l, 8) == 0 && memcmp(rep_payload, bs, 32) != 0);
		CHECK(send_piece(USB_T_BOOT, 0, img, sizeof(img), bs) == 0);
		CHECK(req(USB_BOOT_HASH, l, 8) == 0 && memcmp(rep_payload, bs, 32) == 0);
		/* a write that lands differently: the read-back says so */
		d.corrupt_writes = 1;
		img[5] ^= 1;
		sha256(img, sizeof(img), bs);
		CHECK(send_piece(USB_T_BOOT, 0, img, sizeof(img), bs) == -1 && strstr((char *)rep_payload, "READ BACK DIFFERENT"));
		d.corrupt_writes = 0;
	}
	/* the protected partitions are as they were */
	CHECK(req(USB_PROT, NULL, 0) == 0 && strcmp((char *)rep_payload, prot_before) == 0);

	CHECK(req(USB_REBOOT, "\x02", 1) == 0 && rebooted == 2);
	CHECK(req(USB_REBOOT, "\x03", 1) == -1);

	/* writes wait for the phone's confirm: BEGIN refused, nothing written, until may_write says yes */
	{
		static uint8_t img[64 << 10];
		uint8_t bs[32];
		memset(img, 0x5a, sizeof(img));
		sha256(img, sizeof(img), bs);
		srv.env.may_write = deny;
		uint64_t before = fakedev_find(&d, "BOOT")->writes;
		CHECK(begin(USB_T_BOOT, 0, sizeof(img), bs) == -1 && strstr((char *)rep_payload, "confirm on the phone"));
		CHECK(fakedev_find(&d, "BOOT")->writes == before);
		CHECK(req(USB_PROT, NULL, 0) == 0);             /* reading is not a write */
		allowed = 1;
		CHECK(send_piece(USB_T_BOOT, 0, img, sizeof(img), bs) == 0 && fakedev_find(&d, "BOOT")->writes > before);
	}
	fakedev_free(&d);
	return CHECK_DONE("usb");
}
