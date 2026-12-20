/* SPDX-License-Identifier: MIT-0 */
/*
 * Installing a channel image from a channel server (docs/DESIGN.md "Install protocol"): MANIFEST, boot.img,
 * root.chunks and root.img, fetched over HTTP, each piece checked against the MANIFEST before anything is written.
 *
 *   1. MANIFEST, parsed strictly (common/manifest.c).
 *   2. boot.img, whole, into memory: its sha256 must be boot_sha256. Nothing has been written yet.
 *   3. root.chunks (unless root_chunks_sha256=none): its identity (sha256 of the canonical JSON) must be
 *      root_chunks_sha256, and it must fit USERDATA less the 64 MiB console-log tail.
 *   4. For each chunk whose hash on the phone differs: fetch that byte range of root.img, hash it, and only when it
 *      is the listed hash hand it to the writer (which hashes it again, writes, reads it back).
 *   5. Every chunk re-hashed from the phone: the identity must be root_chunks_sha256 (the gate's VERIFY).
 *   6. BOOT, unless it already holds boot.img: written, read back.
 */
#ifndef SXR_CHANNEL_H
#define SXR_CHANNEL_H
#include "http.h"
#include "../common/manifest.h"

#define CONSOLE_TAIL_BYTES (64ull << 20)        /* USERDATA's last 64 MiB: the kernel's console log */

/* where verified bytes go: in the recovery, flash/ (BOOT and USERDATA); in the tests, fakes */
struct channel_target {
	void *ctx;
	uint64_t userdata_bytes;
	uint64_t chunk_bytes;                   /* ROOT_CHUNK_BYTES; smaller in the tests */
	int (*userdata_hash)(void *ctx, uint64_t off, uint64_t len, uint8_t out[32]);
	int (*userdata_write)(void *ctx, uint64_t off, const uint8_t *buf, size_t len, const uint8_t sha[32]);
	int (*boot_hash)(void *ctx, uint64_t len, uint8_t out[32]);     /* of BOOT's first len bytes */
	int (*boot_write)(void *ctx, const uint8_t *img, size_t len, const uint8_t sha[32]);
};

enum channel_phase { CH_MANIFEST, CH_BOOT_FETCH, CH_CHUNKS, CH_ROOT, CH_VERIFY, CH_BOOT_WRITE, CH_DONE };
struct channel_progress {
	enum channel_phase phase;
	uint32_t chunk, chunks;                 /* CH_ROOT / CH_VERIFY: which chunk of how many */
	uint32_t written, skipped;              /* chunks written, chunks already right */
	uint64_t bytes, total;                  /* bytes fetched so far in this phase, of total */
	const char *hash_state;                 /* "fetching", "sha256 ok", "written, read back ok" ... */
};

struct channel_bufs {
	uint8_t *boot; size_t boot_cap;         /* boot.img (BOOT is 44 MiB on the S9) */
	uint8_t *chunk; size_t chunk_cap;       /* one chunk, and root.chunks' text before that */
	uint8_t (*hashes)[32]; uint32_t hashes_cap;
};

/* 0 on success; else -1 with why (a sentence). progress may be NULL. m receives the MANIFEST. */
int channel_install(const struct net_dialer *d, const char *base_url, const struct channel_target *t,
    const struct channel_bufs *bufs, void (*progress)(void *, const struct channel_progress *), void *pctx,
    struct manifest *m, char why[160]);
#endif
