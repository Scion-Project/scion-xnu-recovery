/* SPDX-License-Identifier: MIT-0 */
/*
 * The device side of the USB protocol on a pretend Galaxy S9 (tests/fakedev.c), over stdin/stdout, for the host
 * client's end-to-end tests (host/test_sxr_usb.py). Like the phone's serial line it prints console text between the
 * frames. Usage: usb_sim CHUNK_BYTES [corrupt-writes]
 */
#include "../usb/server.h"
#include "fakedev.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static struct fakedev d;
static struct usb_server srv;
static unsigned long frames_out;

static long w(void *ctx, const void *buf, size_t n)
{
	(void)ctx;
	if (fwrite(buf, 1, n, stdout) != n) {
		return -1;
	}
	if (++frames_out % 5 == 0) {
		fprintf(stdout, "\r\n[%6lu.000] usb> a console line between frames, SXRU and all\r\n", frames_out);
	}
	fflush(stdout);
	return (long)n;
}

static int rb(void *ctx, int t)
{
	(void)ctx;
	fprintf(stderr, "usb_sim: reboot to %s\n", t == 0 ? "system" : t == 1 ? "recovery" : "download");
	return 0;
}

int main(int argc, char **argv)
{
	uint64_t chunk = argc > 1 ? strtoull(argv[1], NULL, 0) : (1u << 20);
	static uint8_t buf[65536];
	fakedev_s9(&d, (8ull << 30) / 4096);
	d.corrupt_writes = argc > 2;
	uint8_t *piece = malloc(48u << 20);
	struct usb_env env = { &fakedev_ops, &d, chunk, piece, 48u << 20, "SM-G960F (simulated)", "usb_sim", NULL, w, rb,
		NULL, NULL, NULL };
	usb_server_init(&srv, &env);
	fprintf(stdout, "usb> scion-xnu-recovery simulator up\r\n");
	fflush(stdout);
	for (;;) {
		ssize_t n = read(0, buf, sizeof(buf));
		if (n <= 0) {
			break;
		}
		if (usb_server_feed(&srv, buf, (size_t)n) != 0) {
			return 1;
		}
	}
	fprintf(stderr, "usb_sim: %llu frames, %llu errors, %llu bytes of non-frame input\n",
	    (unsigned long long)srv.frames, (unsigned long long)srv.errors, (unsigned long long)srv.dec.dropped);
	return 0;
}
