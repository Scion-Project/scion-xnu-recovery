/* SPDX-License-Identifier: MIT-0 */
#include "channel.h"
#include "../common/crypto.h"
#include "../common/mutate.h"

#include <stdio.h>
#include <string.h>

struct run {
	const struct net_dialer *d;
	struct url base;
	void (*progress)(void *, const struct channel_progress *);
	void *pctx;
	struct channel_progress p;
	char *why;
};

static int fail(struct run *r, const char *fmt, const char *a)
{
	snprintf(r->why, 160, fmt, a ? a : "");
	return -1;
}

static void tell(struct run *r, enum channel_phase ph, const char *state)
{
	r->p.phase = ph;
	r->p.hash_state = state;
	if (r->progress) {
		r->progress(r->pctx, &r->p);
	}
}

/* a whole small file (or the range) into buf; returns its length or -1 */
static long fetch(struct run *r, const char *name, uint64_t off, uint64_t len, uint8_t *buf, size_t cap,
    struct sha256 *h)
{
	struct url u;
	struct http_body b;
	const char *why;
	size_t got = 0;

	if (url_join(&r->base, name, &u) != 0) {
		return fail(r, "the channel URL is too long", NULL);
	}
	if (http_get(r->d, &u, off, len, &b, &why) != 0) {
		snprintf(r->why, 160, "%s: %s", name, why);
		return -1;
	}
	for (;;) {
		if (got == cap) {
			uint8_t extra;
			long x = http_read(&b, &extra, 1);
			http_close(&b);
			return x == 0 ? (long)got : fail(r, "%s is larger than this recovery takes", name);
		}
		long n = http_read(&b, buf + got, cap - got);
		if (n < 0) {
			http_close(&b);
			return fail(r, "%s: the download was cut short or is malformed", name);
		}
		if (n == 0) {
			break;
		}
		if (h) {
			sha256_update(h, buf + got, (size_t)n);
		}
		got += (size_t)n;
		r->p.bytes += (uint64_t)n;
		if (r->progress && (got & ((1u << 20) - 1)) < (size_t)n) {
			r->progress(r->pctx, &r->p);
		}
	}
	http_close(&b);
	if (len && got != len) {
		return fail(r, "%s: the range came back short", name);
	}
	return (long)got;
}

int channel_install(const struct net_dialer *d, const char *base_url, const struct channel_target *t,
    const struct channel_bufs *bufs, void (*progress)(void *, const struct channel_progress *), void *pctx,
    struct manifest *m, char why[160])
{
	struct run r = { .d = d, .progress = progress, .pctx = pctx, .why = why };
	const char *w;
	uint8_t sha[32], boot_sha[32];
	long n;
	struct chunk_list cl = { 0 };

	why[0] = 0;
	if (url_parse(base_url, &r.base, &w) != 0) {
		return fail(&r, "%s", w);
	}
	if (r.base.path[strlen(r.base.path) - 1] != '/' && strlen(r.base.path) + 1 < sizeof(r.base.path)) {
		strcat(r.base.path, "/");       /* the channel is a directory */
	}

	/* 1. MANIFEST */
	tell(&r, CH_MANIFEST, "fetching");
	n = fetch(&r, "MANIFEST", 0, 0, bufs->chunk, 16384, NULL);
	if (n < 0) {
		return -1;
	}
	if (manifest_parse((const char *)bufs->chunk, (size_t)n, m, &w) != 0) {
		return fail(&r, "MANIFEST refused: %s", w);
	}

	/* 2. boot.img: whole, hashed, nothing written */
	struct sha256 h;
	sha256_init(&h);
	r.p.bytes = 0;
	r.p.total = 0;
	tell(&r, CH_BOOT_FETCH, "fetching");
	long boot_len = fetch(&r, "boot.img", 0, 0, bufs->boot, bufs->boot_cap, &h);
	if (boot_len < 0) {
		return -1;
	}
	sha256_final(&h, boot_sha);
	if (SXR_CHECK(42) && !ct_equal(boot_sha, m->boot_sha256, 32)) {
		return fail(&r, "boot.img's sha256 is not the MANIFEST's boot_sha256: nothing was written%s", NULL);
	}
	tell(&r, CH_BOOT_FETCH, "sha256 ok");

	if (m->has_root) {
		/* 3. root.chunks */
		tell(&r, CH_CHUNKS, "fetching");
		n = fetch(&r, "root.chunks", 0, 0, bufs->chunk, bufs->chunk_cap, NULL);
		if (n < 0) {
			return -1;
		}
		cl.sha256 = bufs->hashes;
		cl.capacity = bufs->hashes_cap;
		if (chunks_parse((const char *)bufs->chunk, (size_t)n, &cl, &w) != 0) {
			return fail(&r, "root.chunks refused: %s", w);
		}
		chunks_identity(&cl, sha);
		if (SXR_CHECK(40) && !ct_equal(sha, m->root_chunks_sha256, 32)) {
			return fail(&r, "root.chunks is not the list the MANIFEST's root_chunks_sha256 names: nothing was written%s", NULL);
		}
		if (SXR_CHECK(43) && (t->userdata_bytes < CONSOLE_TAIL_BYTES ||
		    (uint64_t)cl.count > (t->userdata_bytes - CONSOLE_TAIL_BYTES) / t->chunk_bytes)) {
			return fail(&r, "the root image would reach USERDATA's last 64 MiB (the console log): too big, nothing was written%s", NULL);
		}
		if (t->chunk_bytes > bufs->chunk_cap) {
			return fail(&r, "the chunk buffer is smaller than a chunk%s", NULL);
		}

		/* 4. the chunks that differ */
		r.p.chunks = cl.count;
		r.p.total = (uint64_t)cl.count * t->chunk_bytes;
		r.p.bytes = 0;
		for (uint32_t i = 0; i < cl.count; i++) {
			uint64_t off = (uint64_t)i * t->chunk_bytes;
			r.p.chunk = i;
			if (t->userdata_hash(t->ctx, off, t->chunk_bytes, sha) != 0) {
				return fail(&r, "USERDATA could not be read%s", NULL);
			}
			if (ct_equal(sha, cl.sha256[i], 32)) {
				r.p.skipped++;
				r.p.bytes += t->chunk_bytes;
				tell(&r, CH_ROOT, "already on the phone");
				continue;
			}
			tell(&r, CH_ROOT, "fetching");
			sha256_init(&h);
			uint64_t before = r.p.bytes;
			if (fetch(&r, "root.img", off, t->chunk_bytes, bufs->chunk, t->chunk_bytes, &h) < 0) {
				snprintf(why + strlen(why), 160 - strlen(why), " (chunk %u; %u written so far)", i, r.p.written);
				return -1;
			}
			r.p.bytes = before + t->chunk_bytes;
			sha256_final(&h, sha);
			if (SXR_CHECK(41) && !ct_equal(sha, cl.sha256[i], 32)) {
				snprintf(why, 160, "root.img chunk %u is not the hash root.chunks lists: not written (%u written so far)",
				    i, r.p.written);
				return -1;
			}
			tell(&r, CH_ROOT, "sha256 ok, writing");
			if (t->userdata_write(t->ctx, off, bufs->chunk, t->chunk_bytes, sha) != 0) {
				snprintf(why, 160, "writing chunk %u failed (the writer said why in the log)", i);
				return -1;
			}
			r.p.written++;
			tell(&r, CH_ROOT, "written, read back ok");
		}

		/* 5. the whole root, from the phone */
		r.p.bytes = 0;
		for (uint32_t i = 0; i < cl.count; i++) {
			r.p.chunk = i;
			if (t->userdata_hash(t->ctx, (uint64_t)i * t->chunk_bytes, t->chunk_bytes, bufs->hashes[i]) != 0) {
				return fail(&r, "USERDATA could not be read back%s", NULL);
			}
			r.p.bytes += t->chunk_bytes;
			tell(&r, CH_VERIFY, "hashing");
		}
		chunks_identity(&cl, sha);
		if (SXR_CHECK(44) && !ct_equal(sha, m->root_chunks_sha256, 32)) {
			return fail(&r, "VERIFY: USERDATA read back is not the root image (BOOT not written)%s", NULL);
		}
		tell(&r, CH_VERIFY, "root verified");
	}

	/* 6. BOOT */
	r.p.bytes = 0;
	r.p.total = (uint64_t)boot_len;
	if (t->boot_hash(t->ctx, (uint64_t)boot_len, sha) == 0 && ct_equal(sha, boot_sha, 32)) {
		tell(&r, CH_BOOT_WRITE, "BOOT already holds boot.img: not written");
	} else {
		tell(&r, CH_BOOT_WRITE, "writing");
		if (t->boot_write(t->ctx, bufs->boot, (size_t)boot_len, boot_sha) != 0) {
			return fail(&r, "writing BOOT failed (the writer said why in the log)%s", NULL);
		}
		r.p.bytes = (uint64_t)boot_len;
		tell(&r, CH_BOOT_WRITE, "written, read back ok");
	}
	tell(&r, CH_DONE, "installed");
	return 0;
}
